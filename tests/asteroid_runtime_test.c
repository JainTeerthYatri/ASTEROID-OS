#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern int __xpg_strerror_r(int, char *, size_t);
extern int __isoc23_sscanf(const char *, const char *, ...);
extern int __isoc99_sscanf(const char *, const char *, ...);
extern long __isoc23_strtol(const char *, char **, int);
extern unsigned long __isoc23_strtoul(const char *, char **, int);

static void host_exit(int status) {
    register long number __asm__("rax") = 60;
    register long code __asm__("rdi") = status;
    __asm__ volatile ("syscall" : : "a"(number), "D"(code) :
                      "rcx", "r11", "memory");
    for (;;) __asm__ volatile ("pause");
}

static int compare_ints(const void *left, const void *right) {
    int a = *(const int *)left;
    int b = *(const int *)right;
    return a < b ? -1 : a > b ? 1 : 0;
}

void _start(void) {
    uint8_t *memory = (uint8_t *)malloc(37U);
    if (memory == NULL) host_exit(1);
    for (size_t i = 0; i < 37U; ++i) memory[i] = (uint8_t)i;
    memory = (uint8_t *)realloc(memory, 128U);
    if (memory == NULL) host_exit(2);
    for (size_t i = 0; i < 37U; ++i)
        if (memory[i] != (uint8_t)i) host_exit(3);
    free(memory);
    free(memory);

    uint8_t *zeroed = (uint8_t *)calloc(8U, 8U);
    if (zeroed == NULL) host_exit(4);
    for (size_t i = 0; i < 64U; ++i)
        if (zeroed[i] != 0U) host_exit(5);
    free(zeroed);

    void *aligned = NULL;
    if (posix_memalign(&aligned, 4096U, 64U) != 0 ||
        aligned == NULL || ((uintptr_t)aligned & 4095U) != 0U)
        host_exit(6);
    memset(aligned, 0xA5, 64U);
    free(aligned);
    free((void *)(uintptr_t)0x1234U);

    char overlap[16] = "ASTEROID";
    memmove(overlap + 2, overlap, 8U);
    if (memcmp(overlap + 2, "ASTEROID", 8U) != 0) host_exit(7);
    if (strstr("a", "a longer needle") != NULL ||
        strstr("ASTEROID", "ERO") != "ASTEROID" + 3)
        host_exit(8);

    int values[5] = {9, 1, 7, 2, 3};
    static const int expected[5] = {1, 2, 3, 7, 9};
    qsort(values, 5U, sizeof(values[0]), compare_ints);
    for (int i = 0; i < 5; ++i)
        if (values[i] != expected[i]) host_exit(9);

    char *copy = strdup("asteroid");
    if (copy == NULL || strcmp(copy, "asteroid") != 0) host_exit(10);
    free(copy);

    char *end = NULL;
    if (__isoc23_strtol("0x2a!", &end, 0) != 42L || end == NULL || *end != '!')
        host_exit(11);
    if (__isoc23_strtoul("0b1010!", &end, 0) != 10UL || end == NULL || *end != '!')
        host_exit(12);
    int parsed = 0, first = 0, second = 0;
    char word[16];
    if (__isoc23_sscanf("42 asteroid", "%d %s", &parsed, word) != 2 ||
        parsed != 42 || strcmp(word, "asteroid") != 0)
        host_exit(13);
    if (__isoc23_sscanf("123", "%2d%d", &first, &second) != 2 ||
        first != 12 || second != 3)
        host_exit(16);
    first = 0;
    if (__isoc99_sscanf("17", "%d", &first) != 1 || first != 17)
        host_exit(17);

    const unsigned short *const *ctype = __ctype_b_loc();
    const int *const *tolower_table = __ctype_tolower_loc();
    if (((*ctype)['A'] & 0x0100U) == 0U ||
        ((*ctype)['F'] & 0x1000U) == 0U ||
        (*tolower_table)['A'] != 'a') host_exit(15);

    char error_text[64];
    if (__xpg_strerror_r(EINVAL, error_text, sizeof(error_text)) != 0 ||
        strcmp(error_text, "Invalid argument") != 0)
        host_exit(14);

    host_exit(0);
}
