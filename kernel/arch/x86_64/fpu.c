#include <stdint.h>
#include <asteroid/fpu.h>

#define CPUID_FXSR (1U << 24)
#define CPUID_SSE  (1U << 25)
#define CPUID_SSE2 (1U << 26)

#define CR0_MP (1ULL << 1)
#define CR0_EM (1ULL << 2)
#define CR0_TS (1ULL << 3)
#define CR0_NE (1ULL << 5)
#define CR4_OSFXSR (1ULL << 9)
#define CR4_OSXMMEXCPT (1ULL << 10)

static void cpuid_leaf1(uint32_t *edx) {
    uint32_t eax = 1U;
    uint32_t ebx, ecx, result;
    __asm__ volatile ("cpuid"
                      : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(result)
                      :
                      : "memory");
    *edx = result;
}

bool asteroid_fpu_init(void) {
    uint32_t features = 0U;
    cpuid_leaf1(&features);
    if ((features & (CPUID_FXSR | CPUID_SSE | CPUID_SSE2)) !=
        (CPUID_FXSR | CPUID_SSE | CPUID_SSE2)) return false;

    uint64_t cr0 = 0U;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= CR0_MP | CR0_NE;
    cr0 &= ~(CR0_EM | CR0_TS);
    __asm__ volatile ("mov %0, %%cr0" : : "r"(cr0) : "memory");

    uint64_t cr4 = 0U;
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= CR4_OSFXSR | CR4_OSXMMEXCPT;
    __asm__ volatile ("mov %0, %%cr4" : : "r"(cr4) : "memory");

    uint32_t mxcsr = 0x1F80U;
    __asm__ volatile ("fninit");
    __asm__ volatile ("ldmxcsr %0" : : "m"(mxcsr) : "memory");
    return true;
}
