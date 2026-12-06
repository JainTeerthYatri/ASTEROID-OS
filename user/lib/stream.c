#include <asteroid/stream.h>
#include <asteroid/syscall.h>
#include <stddef.h>
#include <stdint.h>

static int64_t asteroid_user_call3(uint64_t number, uint64_t arg1,
                                   uint64_t arg2, uint64_t arg3) {
    int64_t result;
    __asm__ volatile ("int $0x80"
        : "=a"(result)
        : "0"(number), "D"(arg1), "S"(arg2), "d"(arg3)
        : "rcx", "r11", "memory", "cc");
    return result;
}

static int64_t asteroid_user_call4(uint64_t number, uint64_t arg1,
                                   uint64_t arg2, uint64_t arg3,
                                   uint64_t arg4) {
    int64_t result;
    register uint64_t fourth __asm__("r10") = arg4;
    __asm__ volatile ("int $0x80"
        : "=a"(result)
        : "0"(number), "D"(arg1), "S"(arg2), "d"(arg3), "r"(fourth)
        : "rcx", "r11", "memory", "cc");
    return result;
}

static int32_t asteroid_stream_result(int64_t result) {
    if (result > INT32_MAX || result < INT32_MIN) return -5;
    return (int32_t)result;
}

int32_t asteroid_stream_listen(uint16_t local_port) {
    if (local_port == 0U) return ASTEROID_STREAM_EINVAL;
    return asteroid_stream_result(asteroid_user_call3(
        ASTEROID_SYS_TCP_LISTEN, local_port, 0U, 0U));
}

int32_t asteroid_stream_unlisten(uint16_t local_port) {
    if (local_port == 0U) return ASTEROID_STREAM_EINVAL;
    return asteroid_stream_result(asteroid_user_call3(
        ASTEROID_SYS_TCP_UNLISTEN, local_port, 0U, 0U));
}

int32_t asteroid_stream_accept(uint16_t local_port, asteroid_stream_t *out) {
    if (local_port == 0U || out == NULL) return ASTEROID_STREAM_EINVAL;
    out->id = 0U;
    int64_t result = asteroid_user_call3(ASTEROID_SYS_TCP_ACCEPT,
                                         local_port, 0U, 0U);
    if (result < 0) return asteroid_stream_result(result);
    if ((uint64_t)result > UINT32_MAX || result == 0) return -5;
    out->id = (uint32_t)result;
    return 0;
}

int32_t asteroid_stream_connect(uint16_t local_port, uint32_t remote_ipv4,
                                uint16_t remote_port, asteroid_stream_t *out) {
    if (local_port == 0U || remote_ipv4 == 0U || remote_port == 0U ||
        out == NULL) return ASTEROID_STREAM_EINVAL;
    out->id = 0U;
    int64_t result = asteroid_user_call3(ASTEROID_SYS_TCP_CONNECT,
        local_port, remote_ipv4, remote_port);
    if (result < 0) return asteroid_stream_result(result);
    if ((uint64_t)result > UINT32_MAX || result == 0) return -5;
    out->id = (uint32_t)result;
    return 0;
}

int32_t asteroid_stream_status(asteroid_stream_t *stream) {
    if (stream == NULL || stream->id == 0U) return ASTEROID_STREAM_EINVAL;
    return asteroid_stream_result(asteroid_user_call3(
        ASTEROID_SYS_TCP_STATUS, stream->id, 0U, 0U));
}

int32_t asteroid_stream_wait(asteroid_stream_t *stream, uint32_t events,
                             uint64_t timeout_ticks) {
    const uint32_t valid = ASTEROID_STREAM_CONNECTED |
        ASTEROID_STREAM_READABLE | ASTEROID_STREAM_WRITABLE |
        ASTEROID_STREAM_CLOSING;
    if (stream == NULL || stream->id == 0U || events == 0U ||
        (events & ~valid) != 0U) return ASTEROID_STREAM_EINVAL;
    return asteroid_stream_result(asteroid_user_call4(
        ASTEROID_SYS_TCP_WAIT, stream->id, events, timeout_ticks, 0U));
}

int32_t asteroid_stream_send(asteroid_stream_t *stream, const void *data,
                             uint32_t length) {
    if (stream == NULL || stream->id == 0U || data == NULL ||
        length == 0U || length > ASTEROID_STREAM_MAX_TRANSFER)
        return ASTEROID_STREAM_EINVAL;
    return asteroid_stream_result(asteroid_user_call3(
        ASTEROID_SYS_TCP_SEND, stream->id, (uintptr_t)data, length));
}

int32_t asteroid_stream_recv(asteroid_stream_t *stream, void *buffer,
                             uint32_t capacity) {
    if (stream == NULL || stream->id == 0U || buffer == NULL ||
        capacity == 0U || capacity > ASTEROID_STREAM_MAX_TRANSFER)
        return ASTEROID_STREAM_EINVAL;
    return asteroid_stream_result(asteroid_user_call3(
        ASTEROID_SYS_TCP_RECV, stream->id, (uintptr_t)buffer, capacity));
}

int32_t asteroid_stream_close(asteroid_stream_t *stream) {
    if (stream == NULL || stream->id == 0U) return ASTEROID_STREAM_EINVAL;
    int32_t result = asteroid_stream_result(asteroid_user_call3(
        ASTEROID_SYS_TCP_CLOSE, stream->id, 0U, 0U));
    if (result == 0) stream->id = 0U;
    return result;
}
