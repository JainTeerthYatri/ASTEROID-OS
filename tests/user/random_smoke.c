#include <asteroid/random.h>
#include <asteroid/syscall.h>
#include <stdint.h>
#include <stdbool.h>

#ifndef ASTEROID_RANDOM_MODE
#define ASTEROID_RANDOM_MODE 1
#endif

static __attribute__((noreturn)) void random_test_exit(uint64_t code) {
    register uint64_t rax __asm__("rax") = ASTEROID_SYS_EXIT;
    register uint64_t rdi __asm__("rdi") = code;
    __asm__ volatile ("int $0x80"
                      : "+a"(rax)
                      : "D"(rdi)
                      : "memory", "rcx", "r11");
    for (;;) __asm__ volatile ("pause");
}

#if ASTEROID_RANDOM_MODE == 1
static bool bytes_nonzero(const uint8_t *bytes, uint32_t length) {
    uint8_t combined = 0U;
    for (uint32_t i = 0; i < length; ++i) combined |= bytes[i];
    return combined != 0U;
}

static bool bytes_differ(const uint8_t *left, const uint8_t *right,
                         uint32_t length) {
    uint8_t combined = 0U;
    for (uint32_t i = 0; i < length; ++i) combined |= left[i] ^ right[i];
    return combined != 0U;
}
#endif

__attribute__((noreturn)) void _start(void) {
    uint8_t first[32] = {0U};
#if ASTEROID_RANDOM_MODE == 1
    uint8_t second[32] = {0U};
#endif

#if ASTEROID_RANDOM_MODE == 1
    if (asteroid_random_bytes(first, sizeof(first)) != 0) random_test_exit(10U);
    if (asteroid_random_bytes(second, sizeof(second)) != 0) random_test_exit(11U);
    if (!bytes_nonzero(first, sizeof(first)) ||
        !bytes_nonzero(second, sizeof(second))) random_test_exit(12U);
    if (!bytes_differ(first, second, sizeof(first))) random_test_exit(13U);
    if (asteroid_random_bytes(0, 16U) != -14) random_test_exit(14U);
    if (asteroid_random_bytes(first, 4097U) != -22) random_test_exit(15U);
    if (asteroid_random_bytes(first, 0U) != 0) random_test_exit(16U);
#elif ASTEROID_RANDOM_MODE == 2
    if (asteroid_random_bytes(first, sizeof(first)) != -11) random_test_exit(20U);
    if (asteroid_random_bytes(0, 16U) != -14) random_test_exit(21U);
    if (asteroid_random_bytes(first, 4097U) != -22) random_test_exit(22U);
    if (asteroid_random_bytes(first, 0U) != 0) random_test_exit(23U);
#elif ASTEROID_RANDOM_MODE == 3
    if (asteroid_random_bytes(first, sizeof(first)) != -13) random_test_exit(30U);
#else
#error Unsupported ASTEROID_RANDOM_MODE
#endif

    random_test_exit(0U);
}
