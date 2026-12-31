#include <asteroid/roughtime.h>
#include <asteroid/trusted_time.h>
#include <asteroid/stream.h>
#include <asteroid/random.h>
#include <asteroid/syscall.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/sha.h>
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

int32_t asteroid_roughtime_query_tcp_with_nonce(
    uint16_t local_port, uint32_t server_ipv4, uint16_t server_port,
    const uint8_t pinned_server_key[ASTEROID_ROUGHTIME_PUBLIC_KEY_BYTES],
    const uint8_t nonce[ASTEROID_ROUGHTIME_NONCE_BYTES],
    uint32_t timeout_ticks, uint32_t maximum_radius_seconds,
    asteroid_roughtime_sample_t *sample,
    uint8_t *response_packet, size_t response_capacity,
    size_t *response_length) {
    if (local_port == 0U || server_ipv4 == 0U || server_port == 0U ||
        pinned_server_key == NULL || nonce == NULL || sample == NULL ||
        response_packet == NULL || response_length == NULL ||
        response_capacity < ASTEROID_ROUGHTIME_PACKET_BYTES ||
        timeout_ticks == 0U || timeout_ticks > RT_TCP_MAX_TIMEOUT_TICKS ||
        maximum_radius_seconds == 0U ||
        maximum_radius_seconds > ASTEROID_ROUGHTIME_MAX_RADIUS_SECONDS)
        return -22;
    *response_length = 0U;

    uint8_t request[ASTEROID_ROUGHTIME_PACKET_BYTES];
    uint8_t response[ASTEROID_ROUGHTIME_PACKET_BYTES];
    uint8_t header[RT_TCP_HEADER_BYTES];
    size_t request_length = 0U;
    size_t received_length = 0U;
    asteroid_stream_t stream = {0};
    int32_t result = asteroid_roughtime_build_request(nonce,
        pinned_server_key, request, sizeof(request), &request_length);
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

    /* TCP_CONNECT allocates the socket and sends SYN; it does not mean the
       three-way handshake is complete. Wait for CONNECTED before writing. */
    for (;;) {
        int32_t status = asteroid_stream_status(&stream);
        if (status < 0) {
            result = status;
            goto cleanup;
        }
        if (((uint32_t)status & ASTEROID_STREAM_CONNECTED) != 0U) break;
        if (((uint32_t)status & ASTEROID_STREAM_CLOSING) != 0U) {
            result = RT_TCP_ERR_CLOSED;
            goto cleanup;
        }
        result = rt_tcp_wait(&stream,
            ASTEROID_STREAM_CONNECTED | ASTEROID_STREAM_CLOSING,
            start, timeout_ticks);
        if (result < 0) goto cleanup;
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
    received_length = RT_TCP_HEADER_BYTES + (size_t)message_length;
    memcpy(response, header, sizeof(header));
    result = rt_tcp_read_exact(&stream, response + RT_TCP_HEADER_BYTES,
        (size_t)message_length, start, timeout_ticks);
    if (result != 0) goto cleanup;

    result = asteroid_roughtime_verify_response(request, request_length,
        response, received_length, nonce, pinned_server_key,
        maximum_radius_seconds, sample);
    if (result == 0) {
        memcpy(response_packet, response, received_length);
        *response_length = received_length;
    }

cleanup:
    if (stream.id != 0U) {
        int32_t close_result = asteroid_stream_close(&stream);
        if (result == 0 && close_result != 0) result = close_result;
    }
    OPENSSL_cleanse(request, sizeof(request));
    OPENSSL_cleanse(response, sizeof(response));
    OPENSSL_cleanse(header, sizeof(header));
    return result;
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
    uint8_t response[ASTEROID_ROUGHTIME_PACKET_BYTES];
    size_t response_length = 0U;
    int32_t result = asteroid_random_bytes(nonce, sizeof(nonce));
    if (result == 0) {
        result = asteroid_roughtime_query_tcp_with_nonce(
            local_port, server_ipv4, server_port, pinned_server_key, nonce,
            timeout_ticks, maximum_radius_seconds, sample, response,
            sizeof(response), &response_length);
    }
    OPENSSL_cleanse(nonce, sizeof(nonce));
    OPENSSL_cleanse(response, sizeof(response));
    return result;
}

static int rt_tcp_all_zero(const uint8_t *bytes, size_t length) {
    uint8_t aggregate = 0U;
    for (size_t i = 0U; i < length; ++i) aggregate |= bytes[i];
    return aggregate == 0U;
}

static int rt_tcp_hash32(const uint8_t *input, size_t input_length,
                         uint8_t output[32]) {
    uint8_t digest[SHA512_DIGEST_LENGTH];
    unsigned int digest_length = 0U;
    int ok = EVP_Digest(input, input_length, digest, &digest_length,
                        EVP_sha512(), NULL) == 1 &&
             digest_length == SHA512_DIGEST_LENGTH;
    if (ok) memcpy(output, digest, 32U);
    OPENSSL_cleanse(digest, sizeof(digest));
    return ok;
}

static void rt_tcp_backoff_reset(asteroid_roughtime_backoff_t *backoff,
                                  uint64_t now_ticks) {
    backoff->next_retry_ticks = 0U;
    backoff->last_seen_ticks = now_ticks;
    backoff->retry_interval_ticks =
        ASTEROID_ROUGHTIME_INITIAL_BACKOFF_TICKS;
    backoff->initialized = 1U;
}

static void rt_tcp_backoff_schedule_failure(
    asteroid_roughtime_backoff_t *backoff) {
    int64_t now_signed = rt_tcp_ticks();
    if (now_signed < 0) {
        backoff->next_retry_ticks = UINT64_MAX;
        backoff->retry_interval_ticks =
            ASTEROID_ROUGHTIME_MAX_BACKOFF_TICKS;
        backoff->initialized = 1U;
        return;
    }
    uint64_t now = (uint64_t)now_signed;
    uint32_t interval = backoff->retry_interval_ticks;
    if (interval == 0U ||
        interval > ASTEROID_ROUGHTIME_MAX_BACKOFF_TICKS)
        interval = ASTEROID_ROUGHTIME_INITIAL_BACKOFF_TICKS;
    backoff->next_retry_ticks =
        now > UINT64_MAX - interval ? UINT64_MAX : now + interval;
    uint32_t next_interval = interval + interval / 2U;
    backoff->retry_interval_ticks =
        next_interval > ASTEROID_ROUGHTIME_MAX_BACKOFF_TICKS
            ? ASTEROID_ROUGHTIME_MAX_BACKOFF_TICKS : next_interval;
    backoff->last_seen_ticks = now;
    backoff->initialized = 1U;
}

int32_t asteroid_roughtime_consensus(
    const asteroid_roughtime_sample_t *measurements, size_t measurement_count,
    const asteroid_roughtime_server_t *servers, size_t server_count,
    const size_t *server_order, uint32_t maximum_radius_seconds,
    asteroid_roughtime_sample_t *sample) {
    if (measurements == NULL || servers == NULL || server_order == NULL || sample == NULL ||
        server_count < 3U || server_count > ASTEROID_ROUGHTIME_MAX_SERVERS ||
        measurement_count != server_count * 2U ||
        maximum_radius_seconds == 0U ||
        maximum_radius_seconds > ASTEROID_ROUGHTIME_MAX_RADIUS_SECONDS)
        return -22;
    for (size_t i = 0U; i < server_count; ++i) {
        if (server_order[i] >= server_count) return -22;
        for (size_t j = 0U; j < i; ++j)
            if (server_order[i] == server_order[j]) return -22;
    }
    for (size_t i = 0U; i < server_count; ++i) {
        if (servers[i].ipv4 == 0U || servers[i].port == 0U ||
            rt_tcp_all_zero(servers[i].public_key, 32U) ||
            rt_tcp_all_zero(servers[i].operator_id, 32U)) return -22;
        for (size_t j = 0U; j < i; ++j) {
            if (CRYPTO_memcmp(servers[i].operator_id, servers[j].operator_id, 32U) == 0 ||
                CRYPTO_memcmp(servers[i].public_key, servers[j].public_key, 32U) == 0 ||
                (servers[i].ipv4 == servers[j].ipv4 && servers[i].port == servers[j].port))
                return -22;
        }
    }
    uint64_t sorted[ASTEROID_ROUGHTIME_MAX_SERVERS * 2U];
    uint8_t keys[ASTEROID_ROUGHTIME_MAX_SERVERS * 32U] = {0};
    uint8_t key_id[32] = {0};
    for (size_t i = 0U; i < measurement_count; ++i) {
        const asteroid_roughtime_sample_t *a = &measurements[i];
        size_t server_index = server_order[i % server_count];
        if (server_index >= server_count || a->server_count != 1U ||
            a->radius_seconds == 0U ||
            a->midpoint_utc_seconds <= a->radius_seconds ||
            a->midpoint_utc_seconds > UINT64_MAX - (uint64_t)a->radius_seconds)
            return -74;
        uint8_t key_input[33], expected_key_id[32];
        key_input[0] = 0xFFU;
        memcpy(key_input + 1U, servers[server_index].public_key, 32U);
        int key_ok = rt_tcp_hash32(key_input, sizeof(key_input), expected_key_id);
        OPENSSL_cleanse(key_input, sizeof(key_input));
        if (!key_ok) { OPENSSL_cleanse(expected_key_id, sizeof(expected_key_id)); return -5; }
        int key_matches = CRYPTO_memcmp(a->server_key_id, expected_key_id, 32U) == 0;
        OPENSSL_cleanse(expected_key_id, sizeof(expected_key_id));
        if (!key_matches) return -13;
        uint64_t lower = a->midpoint_utc_seconds - a->radius_seconds;
        uint64_t upper = a->midpoint_utc_seconds + a->radius_seconds;
        for (size_t j = i + 1U; j < measurement_count; ++j) {
            const asteroid_roughtime_sample_t *b = &measurements[j];
            if (b->server_count != 1U || b->radius_seconds == 0U ||
                b->midpoint_utc_seconds <= b->radius_seconds ||
                b->midpoint_utc_seconds > UINT64_MAX - (uint64_t)b->radius_seconds)
                return -74;
            uint64_t other_lower =
                b->midpoint_utc_seconds - b->radius_seconds;
            uint64_t other_upper =
                b->midpoint_utc_seconds + b->radius_seconds;
            /* Intervals must overlap in either ordering; checking only the
               first lower bound misses disjoint intervals in reverse order. */
            if (lower > other_upper || other_lower > upper) return -34;
        }
        sorted[i] = a->midpoint_utc_seconds;
    }
    for (size_t i = 1U; i < measurement_count; ++i) {
        uint64_t value = sorted[i]; size_t j = i;
        while (j > 0U && sorted[j - 1U] > value) {
            sorted[j] = sorted[j - 1U]; --j;
        }
        sorted[j] = value;
    }
    uint64_t median = measurement_count % 2U
        ? sorted[measurement_count / 2U]
        : sorted[measurement_count / 2U - 1U] +
          (sorted[measurement_count / 2U] - sorted[measurement_count / 2U - 1U]) / 2U;
    uint64_t radius = 0U;
    for (size_t i = 0U; i < measurement_count; ++i) {
        uint64_t distance = measurements[i].midpoint_utc_seconds > median
            ? measurements[i].midpoint_utc_seconds - median
            : median - measurements[i].midpoint_utc_seconds;
        if (distance > UINT64_MAX - measurements[i].radius_seconds) {
            OPENSSL_cleanse(sorted, sizeof(sorted));
            return -34;
        }
        uint64_t candidate = distance + measurements[i].radius_seconds;
        if (candidate > radius) radius = candidate;
    }
    if (radius == 0U || radius > maximum_radius_seconds || radius > UINT32_MAX)
        return -34;
    for (size_t i = 0U; i < server_count; ++i)
        memcpy(keys + i * 32U, servers[i].public_key, 32U);
    if (!rt_tcp_hash32(keys, server_count * 32U, key_id)) {
        OPENSSL_cleanse(keys, sizeof(keys)); OPENSSL_cleanse(key_id, sizeof(key_id));
        OPENSSL_cleanse(sorted, sizeof(sorted)); return -5;
    }
    sample->midpoint_utc_seconds = median;
    sample->radius_seconds = (uint32_t)radius;
    sample->server_count = (uint32_t)server_count;
    memcpy(sample->server_key_id, key_id, sizeof(sample->server_key_id));
    OPENSSL_cleanse(keys, sizeof(keys)); OPENSSL_cleanse(key_id, sizeof(key_id));
    OPENSSL_cleanse(sorted, sizeof(sorted));
    return 0;
}

int32_t asteroid_roughtime_measurement_tcp(
    uint16_t local_port_base,
    const asteroid_roughtime_server_t *servers, size_t server_count,
    uint32_t timeout_ticks, uint32_t maximum_radius_seconds,
    asteroid_roughtime_backoff_t *backoff,
    asteroid_roughtime_sample_t *sample) {
    if (local_port_base == 0U || servers == NULL || backoff == NULL ||
        sample == NULL || server_count < 3U || server_count > ASTEROID_ROUGHTIME_MAX_SERVERS ||
        (uint32_t)local_port_base + (uint32_t)(2U * server_count) - 1U >
            UINT16_MAX ||
        timeout_ticks == 0U || timeout_ticks > RT_TCP_MAX_TIMEOUT_TICKS ||
        maximum_radius_seconds == 0U ||
        maximum_radius_seconds > ASTEROID_ROUGHTIME_MAX_RADIUS_SECONDS)
        return -22;

    for (size_t i = 0U; i < server_count; ++i) {
        if (servers[i].ipv4 == 0U || servers[i].port == 0U ||
            rt_tcp_all_zero(servers[i].public_key, 32U) ||
            rt_tcp_all_zero(servers[i].operator_id, 32U))
            return -22;
        for (size_t j = 0U; j < i; ++j) {
            if (CRYPTO_memcmp(servers[i].operator_id,
                              servers[j].operator_id, 32U) == 0 ||
                CRYPTO_memcmp(servers[i].public_key,
                              servers[j].public_key, 32U) == 0 ||
                (servers[i].ipv4 == servers[j].ipv4 &&
                 servers[i].port == servers[j].port))
                return -22;
        }
    }

    int64_t start_signed = rt_tcp_ticks();
    if (start_signed < 0) return -5;
    uint64_t start_ticks = (uint64_t)start_signed;
    if (backoff->initialized != 1U) {
        rt_tcp_backoff_reset(backoff, start_ticks);
    } else {
        if (start_ticks < backoff->last_seen_ticks) return -34;
        backoff->last_seen_ticks = start_ticks;
        if (backoff->next_retry_ticks > start_ticks) return -11;
        backoff->next_retry_ticks = 0U;
        if (backoff->retry_interval_ticks == 0U ||
            backoff->retry_interval_ticks >
                ASTEROID_ROUGHTIME_MAX_BACKOFF_TICKS)
            backoff->retry_interval_ticks =
                ASTEROID_ROUGHTIME_INITIAL_BACKOFF_TICKS;
    }

    size_t query_count = server_count * 2U;
    asteroid_roughtime_sample_t samples[ASTEROID_ROUGHTIME_MAX_SERVERS * 2U];
    uint64_t sorted_midpoints[ASTEROID_ROUGHTIME_MAX_SERVERS * 2U];
    uint8_t nonce[32], random_suffix[32], shuffle_bytes[4];
    uint8_t response[ASTEROID_ROUGHTIME_PACKET_BYTES];
    uint8_t hash_input[ASTEROID_ROUGHTIME_PACKET_BYTES + 32U];
    uint8_t server_keys[ASTEROID_ROUGHTIME_MAX_SERVERS * 32U];
    uint8_t quorum_key_id[32];
    size_t order[ASTEROID_ROUGHTIME_MAX_SERVERS];
    size_t response_length = 0U;
    int32_t result = asteroid_random_bytes(nonce, sizeof(nonce));
    if (result != 0) goto failed;

    for (size_t i = 0U; i < server_count; ++i) order[i] = i;
    /* Uniform Fisher-Yates permutation: query a random server order, then
       repeat that exact order for the second chained measurement pass. */
    for (size_t i = server_count - 1U; i > 0U; --i) {
        uint32_t bound = (uint32_t)(i + 1U);
        uint32_t threshold = (uint32_t)(0U - bound) % bound;
        uint32_t random_value;
        do {
            result = asteroid_random_bytes(shuffle_bytes,
                                             sizeof(shuffle_bytes));
            if (result != 0) goto failed;
            random_value = rt_tcp_read_le32(shuffle_bytes);
        } while (random_value < threshold);
        size_t selected = (size_t)(random_value % bound);
        size_t temporary = order[i];
        order[i] = order[selected];
        order[selected] = temporary;
    }

    for (size_t i = 0U; i < query_count; ++i) {
        const asteroid_roughtime_server_t *server =
            &servers[order[i % server_count]];
        uint16_t local_port =
            (uint16_t)((uint32_t)local_port_base + (uint32_t)i);
        result = asteroid_roughtime_query_tcp_with_nonce(
            local_port, server->ipv4, server->port, server->public_key,
            nonce, timeout_ticks, maximum_radius_seconds, &samples[i],
            response, sizeof(response), &response_length);
        if (result != 0) goto failed;
        if (i + 1U < query_count) {
            result = asteroid_random_bytes(random_suffix,
                                             sizeof(random_suffix));
            if (result != 0) goto failed;
            if (response_length > ASTEROID_ROUGHTIME_PACKET_BYTES) {
                result = -74;
                goto failed;
            }
            memcpy(hash_input, response, response_length);
            memcpy(hash_input + response_length, random_suffix,
                   sizeof(random_suffix));
            if (!rt_tcp_hash32(hash_input,
                    response_length + sizeof(random_suffix), nonce)) {
                result = -5;
                goto failed;
            }
        }
    }

    result = asteroid_roughtime_consensus(samples, query_count, servers,
        server_count, order, maximum_radius_seconds, sample);
    if (result != 0) goto failed;
    result = 0;
    {
        int64_t completed_ticks = rt_tcp_ticks();
        if (completed_ticks >= 0)
            rt_tcp_backoff_reset(backoff, (uint64_t)completed_ticks);
    }
    goto cleanup;

failed:
    rt_tcp_backoff_schedule_failure(backoff);
cleanup:
    OPENSSL_cleanse(samples, sizeof(samples));
    OPENSSL_cleanse(sorted_midpoints, sizeof(sorted_midpoints));
    OPENSSL_cleanse(order, sizeof(order));
    OPENSSL_cleanse(nonce, sizeof(nonce));
    OPENSSL_cleanse(random_suffix, sizeof(random_suffix));
    OPENSSL_cleanse(shuffle_bytes, sizeof(shuffle_bytes));
    OPENSSL_cleanse(response, sizeof(response));
    OPENSSL_cleanse(hash_input, sizeof(hash_input));
    OPENSSL_cleanse(server_keys, sizeof(server_keys));
    OPENSSL_cleanse(quorum_key_id, sizeof(quorum_key_id));
    return result;
}
