#include <asteroid/roughtime.h>
#include <asteroid/trusted_time.h>
#include <asteroid/stream.h>
#include <asteroid/random.h>
#include <asteroid/syscall.h>
#include <openssl/crypto.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define RT_TCP_CHUNK_BYTES 512U
#define RT_TCP_MAX_TIMEOUT_TICKS 6000U
#define RT_TCP_HEADER_BYTES 12U
#define RT_TCP_ERR_TIMEOUT (-110)
#define RT_TCP_ERR_CLOSED (-104)

static int64_t rt_tcp_ticks(void) {
    register uint64_t number __asm__("rax") = ASTEROID_SYS_TICKS;
    __asm__ volatile ("int $0x80" : "+a"(number) : :
                      "memory", "rcx", "r11");
    return (int64_t)number;
}

static uint32_t rt_tcp_read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t rt_tcp_remaining(uint64_t start, uint32_t timeout_ticks) {
    int64_t now_signed = rt_tcp_ticks();
    if (now_signed < 0) return 0U;
    uint64_t now = (uint64_t)now_signed;
    if (now < start || now - start >= timeout_ticks) return 0U;
    return timeout_ticks - (uint32_t)(now - start);
}

static int32_t rt_tcp_wait(asteroid_stream_t *stream, uint32_t events,
                           uint64_t start, uint32_t timeout_ticks) {
    uint32_t remaining = rt_tcp_remaining(start, timeout_ticks);
    if (remaining == 0U) return RT_TCP_ERR_TIMEOUT;
    int32_t result = asteroid_stream_wait(stream, events, remaining);
    if (result == 0) return RT_TCP_ERR_TIMEOUT;
    if (result < 0) return result;
    return (((uint32_t)result & events) != 0U) ? 0 : RT_TCP_ERR_CLOSED;
}

static int32_t rt_tcp_send_all(asteroid_stream_t *stream, const uint8_t *data,
                               size_t length, uint64_t start,
                               uint32_t timeout_ticks) {
    size_t offset = 0U;
    while (offset < length) {
        size_t remaining = length - offset;
        uint32_t chunk = remaining > RT_TCP_CHUNK_BYTES
            ? RT_TCP_CHUNK_BYTES : (uint32_t)remaining;
        int32_t sent = asteroid_stream_send(stream, data + offset, chunk);
        if (sent > 0) {
            if ((uint32_t)sent > chunk) return -5;
            offset += (size_t)sent;
            continue;
        }
        if (sent != -11) return sent == 0 ? RT_TCP_ERR_CLOSED : sent;
        int32_t waited = rt_tcp_wait(stream,
            ASTEROID_STREAM_WRITABLE, start, timeout_ticks);
        if (waited < 0) return waited;
    }
    return 0;
}

static int32_t rt_tcp_read_exact(asteroid_stream_t *stream, uint8_t *data,
                                size_t length, uint64_t start,
                                uint32_t timeout_ticks) {
    size_t offset = 0U;
    while (offset < length) {
        size_t remaining = length - offset;
        uint32_t chunk = remaining > RT_TCP_CHUNK_BYTES
            ? RT_TCP_CHUNK_BYTES : (uint32_t)remaining;
        int32_t received = asteroid_stream_recv(stream, data + offset, chunk);
        if (received > 0) {
            if ((uint32_t)received > chunk) return -5;
            offset += (size_t)received;
            continue;
        }
        if (received != -11)
            return received == 0 ? RT_TCP_ERR_CLOSED : received;
        int32_t waited = rt_tcp_wait(stream,
            ASTEROID_STREAM_READABLE, start, timeout_ticks);
        if (waited < 0) return waited;
    }
    return 0;
}

int32_t asteroid_roughtime_query_tcp(
    uint16_t local_port, uint32_t server_ipv4, uint16_t server_port,
    const uint8_t pinned_server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES],
    uint32_t timeout_ticks, uint32_t maximum_radius_seconds,
    asteroid_roughtime_sample_t *sample) {
    if (local_port == 0U || server_ipv4 == 0U || server_port == 0U ||
        pinned_server_key == NULL || sample == NULL ||
        timeout_ticks == 0U || timeout_ticks > RT_TCP_MAX_TIMEOUT_TICKS ||
        maximum_radius_seconds == 0U ||
        maximum_radius_seconds > ASTEROID_ROUGHTIME_MAX_RADIUS_SECONDS)
        return -22;

    uint8_t nonce[ASTEROID_ROUGHTIME_NONCE_BYTES];
    uint8_t request[ASTEROID_ROUGHTIME_PACKET_BYTES];
    uint8_t response[ASTEROID_ROUGHTIME_PACKET_BYTES];
    uint8_t header[RT_TCP_HEADER_BYTES];
    size_t request_length = 0U;
    size_t response_length = 0U;
    asteroid_stream_t stream = {0};
    int32_t result = asteroid_random_bytes(nonce, sizeof(nonce));
    if (result != 0) goto cleanup;
    result = asteroid_roughtime_build_request(nonce, pinned_server_key,
        request, sizeof(request), &request_length);
    if (result != 0) goto cleanup;

    int64_t start_signed = rt_tcp_ticks();
    if (start_signed < 0) {
        result = -5;
        goto cleanup;
    }
    uint64_t start = (uint64_t)start_signed;
    int32_t connected;
    uint32_t retry_delay_ticks = ASTEROID_TRUSTED_TIME_TICKS_PER_SECOND;
    uint64_t next_connect_retry = start;
    for (;;) {
        int64_t now_signed = rt_tcp_ticks();
        if (now_signed < 0) {
            result = -5;
            goto cleanup;
        }
        uint64_t now = (uint64_t)now_signed;
        if (now < next_connect_retry) {
            if (rt_tcp_remaining(start, timeout_ticks) == 0U) {
                result = RT_TCP_ERR_TIMEOUT;
                goto cleanup;
            }
            __asm__ volatile ("pause");
            continue;
        }
        connected = asteroid_stream_connect(local_port, server_ipv4,
                                             server_port, &stream);
        if (connected >= 0) break;
        if (connected != -11) {
            result = connected;
            goto cleanup;
        }
        if (rt_tcp_remaining(start, timeout_ticks) == 0U) {
            result = RT_TCP_ERR_TIMEOUT;
            goto cleanup;
        }
        /* RFC 10049 requires exponential TCP connection backoff. */
        uint32_t remaining_ticks = rt_tcp_remaining(start, timeout_ticks);
        if (retry_delay_ticks > remaining_ticks)
            retry_delay_ticks = remaining_ticks;
        next_connect_retry = now + retry_delay_ticks;
        uint32_t next_delay = retry_delay_ticks + retry_delay_ticks / 2U;
        retry_delay_ticks = next_delay > timeout_ticks
            ? timeout_ticks : next_delay;
    }
    if (stream.id == 0U) {
        result = -5;
        goto cleanup;
    }

    result = rt_tcp_send_all(&stream, request, request_length, start,
                             timeout_ticks);
    if (result != 0) goto cleanup;
    result = rt_tcp_read_exact(&stream, header, sizeof(header), start,
                               timeout_ticks);
    if (result != 0) goto cleanup;
    if (memcmp(header, "ROUGHTIM", 8U) != 0) {
        result = -74;
        goto cleanup;
    }
    uint32_t message_length = rt_tcp_read_le32(header + 8U);
    if ((size_t)message_length > request_length - RT_TCP_HEADER_BYTES ||
        (size_t)message_length + RT_TCP_HEADER_BYTES > sizeof(response)) {
        result = -74;
        goto cleanup;
    }
    response_length = RT_TCP_HEADER_BYTES + (size_t)message_length;
    memcpy(response, header, sizeof(header));
    result = rt_tcp_read_exact(&stream, response + RT_TCP_HEADER_BYTES,
        (size_t)message_length, start, timeout_ticks);
    if (result != 0) goto cleanup;

    result = asteroid_roughtime_verify_response(request, request_length,
        response, response_length, nonce, pinned_server_key,
        maximum_radius_seconds, sample);

cleanup:
    if (stream.id != 0U) {
        int32_t close_result = asteroid_stream_close(&stream);
        if (result == 0 && close_result != 0) result = close_result;
    }
    OPENSSL_cleanse(nonce, sizeof(nonce));
    OPENSSL_cleanse(request, sizeof(request));
    OPENSSL_cleanse(response, sizeof(response));
    OPENSSL_cleanse(header, sizeof(header));
    return result;
}
