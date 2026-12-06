#include <asteroid/syscall.h>
#include <stdint.h>

static volatile uint64_t bss_probe[8];
static volatile uint64_t data_probe = 0x41535445524F4944ULL;
static const volatile char rodata_probe[] = "ASTEROID_RODATA_OK";

static __attribute__((noreturn)) void exit_test(uint64_t code) {
    register uint64_t rax __asm__("rax") = ASTEROID_SYS_EXIT;
    register uint64_t rdi __asm__("rdi") = code;
    __asm__ volatile ("int $0x80"
                      : "+a"(rax)
                      : "D"(rdi)
                      : "memory", "rcx", "r11");
    for (;;) __asm__ volatile ("pause");
}

__attribute__((noreturn)) void _start(void) {
    for (uint32_t i = 0; i < 8U; ++i)
        if (bss_probe[i] != 0U) exit_test(10U + i);
    if (data_probe != 0x41535445524F4944ULL) exit_test(20U);
    if (rodata_probe[0] != 'A' || rodata_probe[12] != 'A') exit_test(21U);
    bss_probe[3] = 0x123456789ABCDEF0ULL;
    if (bss_probe[3] != 0x123456789ABCDEF0ULL) exit_test(22U);
    data_probe ^= bss_probe[3];
    if (data_probe == 0U) exit_test(23U);
    exit_test(0U);
}
