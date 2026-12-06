#include <asteroid/random.h>
#include <asteroid/syscall.h>

static int64_t asteroid_user_call2(uint64_t number, uint64_t arg1,
                                   uint64_t arg2) {
    register uint64_t rax __asm__("rax") = number;
    register uint64_t rdi __asm__("rdi") = arg1;
    register uint64_t rsi __asm__("rsi") = arg2;
    __asm__ volatile ("int $0x80"
                      : "+a"(rax)
                      : "D"(rdi), "S"(rsi)
                      : "memory", "rcx", "r11");
    return (int64_t)rax;
}

int32_t asteroid_random_bytes(void *buffer, uint32_t length) {
    int64_t result = asteroid_user_call2(ASTEROID_SYS_RANDOM_BYTES,
                                         (uint64_t)(uintptr_t)buffer,
                                         (uint64_t)length);
    if (result < 0) return (int32_t)result;
    return result == (int64_t)length ? 0 : -11;
}
