#include <asteroid/stream.h>
#include <stdint.h>

static __attribute__((noreturn)) void stream_test_exit(int32_t status) {
    register uint64_t number __asm__("rax") = 2U;
    register uint64_t code __asm__("rdi") = (uint64_t)(int64_t)status;
    __asm__ volatile ("int $0x80" : "+a"(number) : "D"(code) : "rcx", "r11", "memory", "cc");
    __builtin_unreachable();
}

__attribute__((noreturn)) void _start(void) {
    asteroid_stream_t accepted = {0U};
    asteroid_stream_t stale = {0x00000101U};
    if (asteroid_stream_status(&stale) != -9)
        stream_test_exit(8);
    if (asteroid_stream_wait(&stale, ASTEROID_STREAM_CONNECTED, 1U) != -9)
        stream_test_exit(9);
    if (asteroid_stream_wait(&stale, 0U, 1U) != ASTEROID_STREAM_EINVAL)
        stream_test_exit(10);
    if (asteroid_stream_listen(0U) != ASTEROID_STREAM_EINVAL)
        stream_test_exit(1);
    int32_t listen_result = asteroid_stream_listen(8089U);
    if (listen_result == 0) {
        if (asteroid_stream_accept(8089U, &accepted) != ASTEROID_STREAM_EAGAIN)
            stream_test_exit(3);
        if (accepted.id != 0U)
            stream_test_exit(4);
        if (asteroid_stream_unlisten(8089U) != 0)
            stream_test_exit(5);
    } else if (listen_result == -98) {
        /* The kernel intentionally refuses TCP when its RNG is unavailable.
           This still verifies the user-to-kernel syscall and errno ABI. */
        if (asteroid_stream_accept(8089U, &accepted) != -9)
            stream_test_exit(6);
        if (asteroid_stream_unlisten(8089U) != -9)
            stream_test_exit(7);
    } else {
        stream_test_exit(2);
    }
    stream_test_exit(0);
}
