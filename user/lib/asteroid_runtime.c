#define _GNU_SOURCE 1
#include <asteroid/syscall.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/* Declare the small libc ABI subset explicitly. Avoid the host stdlib.h
   C23 redirects, which alias strtol/strtoul to __isoc23_* symbols. */
void *malloc(size_t size);
void free(void *pointer);
void *calloc(size_t count, size_t size);
void *realloc(void *pointer, size_t size);
int posix_memalign(void **result, size_t alignment, size_t size);
void qsort(void *base, size_t count, size_t size,
           int (*compare)(const void *, const void *));
void abort(void);
char *getenv(const char *name);
char *secure_getenv(const char *name);
long strtol(const char *text, char **end, int base);
unsigned long strtoul(const char *text, char **end, int base);

/* The host headers may expose fortified or type-generic function macros.
   These freestanding implementations must provide ordinary ABI symbols. */
#undef memchr
#undef memcmp
#undef memcpy
#undef memmove
#undef memset
#undef strchr
#undef strcmp
#undef strcpy
#undef strcspn
#undef strdup
#undef strlen
#undef strncmp
#undef strncpy
#undef strpbrk
#undef strrchr
#undef strspn
#undef strstr
#undef strtol
#undef strtoul
#undef malloc
#undef calloc
#undef realloc
#undef free
#undef qsort
#undef abort
#undef getenv
#undef time
#undef gmtime
#undef clock_gettime
#undef nanosleep
#undef gettimeofday
#undef getpid
#undef stat
#undef opendir
#undef readdir
#undef closedir

#define ASTEROID_RUNTIME_HEAP_BYTES (4U * 1024U * 1024U)
#define ASTEROID_RUNTIME_TICKS_PER_SECOND 100U
#define ASTEROID_HEAP_MAGIC 0x41535452544D454DULL
#define ASTEROID_HEAP_FREE 0U
#define ASTEROID_HEAP_USED 1U
#define ASTEROID_HEAP_ALIGN 16U

typedef struct asteroid_heap_block asteroid_heap_block_t;
struct asteroid_heap_block {
    size_t capacity;
    size_t requested;
    asteroid_heap_block_t *previous;
    asteroid_heap_block_t *next;
    uint64_t magic;
    uint32_t state;
    uint32_t reserved;
    uint64_t reserved2;
    asteroid_heap_block_t *backref;
};

_Static_assert(sizeof(asteroid_heap_block_t) == 64U,
               "ASTEROID heap header must remain 64 bytes");

static union {
    max_align_t alignment;
    uint8_t bytes[ASTEROID_RUNTIME_HEAP_BYTES];
} asteroid_heap_storage;
static asteroid_heap_block_t *asteroid_heap_first;
static int asteroid_errno_value;

static int *asteroid_errno_location(void) { return &asteroid_errno_value; }
int *__errno_location(void) { return asteroid_errno_location(); }

static size_t align_size(size_t value) {
    if (value > SIZE_MAX - (ASTEROID_HEAP_ALIGN - 1U)) return 0U;
    return (value + ASTEROID_HEAP_ALIGN - 1U) &
           ~(size_t)(ASTEROID_HEAP_ALIGN - 1U);
}

static void heap_initialize(void) {
    if (asteroid_heap_first != NULL) return;
    asteroid_heap_first = (asteroid_heap_block_t *)asteroid_heap_storage.bytes;
    asteroid_heap_first->capacity =
        sizeof(asteroid_heap_storage.bytes) - sizeof(*asteroid_heap_first);
    asteroid_heap_first->requested = 0U;
    asteroid_heap_first->previous = NULL;
    asteroid_heap_first->next = NULL;
    asteroid_heap_first->magic = ASTEROID_HEAP_MAGIC;
    asteroid_heap_first->state = ASTEROID_HEAP_FREE;
    asteroid_heap_first->reserved = 0U;
    asteroid_heap_first->reserved2 = 0U;
    asteroid_heap_first->backref = asteroid_heap_first;
}

static asteroid_heap_block_t *heap_block_from_pointer(const void *pointer) {
    if (pointer == NULL) return NULL;
    heap_initialize();
    uintptr_t p = (uintptr_t)pointer;
    uintptr_t begin = (uintptr_t)asteroid_heap_storage.bytes;
    uintptr_t end = begin + sizeof(asteroid_heap_storage.bytes);
    if (p < begin + sizeof(asteroid_heap_block_t) || p >= end) return NULL;
    for (asteroid_heap_block_t *block = asteroid_heap_first;
         block != NULL; block = block->next) {
        if (block->magic != ASTEROID_HEAP_MAGIC) return NULL;
        uintptr_t block_begin = (uintptr_t)(block + 1);
        uintptr_t block_end = block_begin + block->capacity;
        if (p == block->reserved2 && p >= block_begin && p < block_end &&
            block->state == ASTEROID_HEAP_USED &&
            *((asteroid_heap_block_t * const *)(p - sizeof(asteroid_heap_block_t *))) == block)
            return block;
    }
    return NULL;
}

void *malloc(size_t requested) {
    if (requested == 0U) return NULL;
    size_t size = align_size(requested);
    if (size == 0U) return NULL;
    heap_initialize();

    for (asteroid_heap_block_t *block = asteroid_heap_first;
         block != NULL; block = block->next) {
        if (block->magic != ASTEROID_HEAP_MAGIC) return NULL;
        if (block->state != ASTEROID_HEAP_FREE || block->capacity < size)
            continue;

        size_t remainder = block->capacity - size;
        if (remainder >= sizeof(*block) + ASTEROID_HEAP_ALIGN) {
            uint8_t *payload = (uint8_t *)(block + 1);
            asteroid_heap_block_t *split =
                (asteroid_heap_block_t *)(payload + size);
            split->capacity = remainder - sizeof(*split);
            split->requested = 0U;
            split->previous = block;
            split->next = block->next;
            split->magic = ASTEROID_HEAP_MAGIC;
            split->state = ASTEROID_HEAP_FREE;
            split->reserved = 0U;
            split->reserved2 = 0U;
            split->backref = split;
            if (split->next != NULL) split->next->previous = split;
            block->next = split;
            block->capacity = size;
        }

        block->state = ASTEROID_HEAP_USED;
        block->requested = requested;
        block->backref = block;
        block->reserved2 = (uint64_t)(uintptr_t)(block + 1);
        return block + 1;
    }
    asteroid_errno_value = ENOMEM;
    return NULL;
}

static void heap_merge_next(asteroid_heap_block_t *block) {
    asteroid_heap_block_t *next = block->next;
    if (next == NULL || next->magic != ASTEROID_HEAP_MAGIC ||
        next->state != ASTEROID_HEAP_FREE) return;
    block->capacity += sizeof(*next) + next->capacity;
    block->next = next->next;
    if (block->next != NULL) block->next->previous = block;
    next->magic = 0U;
}

void free(void *pointer) {
    if (pointer == NULL) return;
    asteroid_heap_block_t *block = heap_block_from_pointer(pointer);
    if (block == NULL) return;
    volatile uint8_t *wipe = (volatile uint8_t *)(block + 1);
    for (size_t i = 0; i < block->capacity; ++i) wipe[i] = 0U;
    block->state = ASTEROID_HEAP_FREE;
    block->requested = 0U;
    block->reserved2 = 0U;
    heap_merge_next(block);
    if (block->previous != NULL &&
        block->previous->magic == ASTEROID_HEAP_MAGIC &&
        block->previous->state == ASTEROID_HEAP_FREE) {
        block = block->previous;
        heap_merge_next(block);
    }
}

void *calloc(size_t count, size_t size) {
    if (count != 0U && size > SIZE_MAX / count) {
        asteroid_errno_value = ENOMEM;
        return NULL;
    }
    size_t total = count * size;
    void *memory = malloc(total);
    if (memory == NULL) return NULL;
    memset(memory, 0, total);
    return memory;
}

void *realloc(void *pointer, size_t size) {
    if (pointer == NULL) return malloc(size);
    if (size == 0U) { free(pointer); return NULL; }
    asteroid_heap_block_t *block = heap_block_from_pointer(pointer);
    if (block == NULL) { asteroid_errno_value = EINVAL; return NULL; }
    size_t old_size = block->requested;
    void *replacement = malloc(size);
    if (replacement == NULL) return NULL;
    memcpy(replacement, pointer, old_size < size ? old_size : size);
    free(pointer);
    return replacement;
}

int posix_memalign(void **result, size_t alignment, size_t size) {
    if (alignment < sizeof(void *) ||
        (alignment & (alignment - 1U)) != 0U ||
        alignment % sizeof(void *) != 0U) return EINVAL;
    if (alignment > SIZE_MAX - sizeof(void *) ||
        size > SIZE_MAX - alignment - sizeof(void *)) return ENOMEM;
    void *raw = malloc(size + alignment + sizeof(void *));
    if (raw == NULL) return ENOMEM;
    asteroid_heap_block_t *block = heap_block_from_pointer(raw);
    uintptr_t start = (uintptr_t)raw + sizeof(void *);
    uintptr_t aligned = (start + alignment - 1U) & ~(uintptr_t)(alignment - 1U);
    *((asteroid_heap_block_t **)(aligned - sizeof(void *))) = block;
    block->requested = size;
    block->reserved2 = (uint64_t)aligned;
    *result = (void *)aligned;
    return 0;
}

void *memset(void *destination, int value, size_t length) {
    uint8_t *out = (uint8_t *)destination;
    for (size_t i = 0; i < length; ++i) out[i] = (uint8_t)value;
    return destination;
}

void *memcpy(void *destination, const void *source, size_t length) {
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    for (size_t i = 0; i < length; ++i) out[i] = in[i];
    return destination;
}

void *memmove(void *destination, const void *source, size_t length) {
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    uintptr_t out_address = (uintptr_t)out;
    uintptr_t in_address = (uintptr_t)in;
    if (out_address < in_address) {
        for (size_t i = 0; i < length; ++i) out[i] = in[i];
    } else if (out_address > in_address) {
        for (size_t i = length; i != 0U; --i) out[i - 1U] = in[i - 1U];
    }
    return destination;
}

int memcmp(const void *left, const void *right, size_t length) {
    const uint8_t *a = (const uint8_t *)left;
    const uint8_t *b = (const uint8_t *)right;
    for (size_t i = 0; i < length; ++i)
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return 0;
}

void *memchr(const void *memory, int value, size_t length) {
    const uint8_t *bytes = (const uint8_t *)memory;
    for (size_t i = 0; i < length; ++i)
        if (bytes[i] == (uint8_t)value) return (void *)(bytes + i);
    return NULL;
}

size_t strlen(const char *text) {
    size_t length = 0U;
    while (text[length] != '\0') ++length;
    return length;
}

int strcmp(const char *left, const char *right) {
    while (*left != '\0' && *left == *right) { ++left; ++right; }
    return (unsigned char)*left < (unsigned char)*right ? -1 :
           (unsigned char)*left > (unsigned char)*right ? 1 : 0;
}

int strncmp(const char *left, const char *right, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        unsigned char a = (unsigned char)left[i], b = (unsigned char)right[i];
        if (a != b) return a < b ? -1 : 1;
        if (a == 0U) return 0;
    }
    return 0;
}

char *strcpy(char *destination, const char *source) {
    char *result = destination;
    while ((*destination++ = *source++) != '\0') {}
    return result;
}

char *strncpy(char *destination, const char *source, size_t length) {
    size_t i = 0U;
    while (i < length && source[i] != '\0') { destination[i] = source[i]; ++i; }
    while (i < length) destination[i++] = '\0';
    return destination;
}

char *strchr(const char *text, int value) {
    unsigned char target = (unsigned char)value;
    for (;;) {
        if ((unsigned char)*text == target) return (char *)text;
        if (*text == '\0') return NULL;
        ++text;
    }
}

char *strrchr(const char *text, int value) {
    unsigned char target = (unsigned char)value;
    const char *last = NULL;
    do { if ((unsigned char)*text == target) last = text; } while (*text++ != '\0');
    return (char *)last;
}

char *strstr(const char *text, const char *needle) {
    size_t n = strlen(needle);
    if (n == 0U) return (char *)text;
    size_t remaining = strlen(text);
    for (; *text != '\0' && remaining >= n; ++text, --remaining)
        if (*text == *needle && memcmp(text, needle, n) == 0) return (char *)text;
    return NULL;
}

char *strpbrk(const char *text, const char *accept) {
    for (; *text != '\0'; ++text)
        if (strchr(accept, *text) != NULL) return (char *)text;
    return NULL;
}

size_t strspn(const char *text, const char *accept) {
    size_t n = 0U;
    while (text[n] != '\0' && strchr(accept, text[n]) != NULL) ++n;
    return n;
}

size_t strcspn(const char *text, const char *reject) {
    size_t n = 0U;
    while (text[n] != '\0' && strchr(reject, text[n]) == NULL) ++n;
    return n;
}

char *strdup(const char *text) {
    size_t length = strlen(text);
    if (length == SIZE_MAX) return NULL;
    char *copy = (char *)malloc(length + 1U);
    if (copy != NULL) memcpy(copy, text, length + 1U);
    return copy;
}

static int ascii_space(unsigned char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}
static int digit_value(unsigned char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'z') return (int)(c - 'a') + 10;
    if (c >= 'A' && c <= 'Z') return (int)(c - 'A') + 10;
    return -1;
}

long strtol(const char *text, char **end, int base) {
    const char *p = text;
    while (ascii_space((unsigned char)*p)) ++p;
    int negative = 0;
    if (*p == '+' || *p == '-') { negative = *p == '-'; ++p; }
    if ((base == 0 || base == 16) && p[0] == '0' &&
        (p[1] == 'x' || p[1] == 'X')) { base = 16; p += 2; }
    else if ((base == 0 || base == 2) && p[0] == '0' &&
             (p[1] == 'b' || p[1] == 'B')) { base = 2; p += 2; }
    else if (base == 0) base = *p == '0' ? 8 : 10;
    if (base < 2 || base > 36) { asteroid_errno_value = EINVAL; if (end) *end = (char *)text; return 0; }
    unsigned long limit = negative ? (unsigned long)LONG_MAX + 1UL : (unsigned long)LONG_MAX;
    unsigned long value = 0UL;
    int any = 0, overflow = 0, digit;
    while ((digit = digit_value((unsigned char)*p)) >= 0 && digit < base) {
        any = 1;
        if (value > (limit - (unsigned long)digit) / (unsigned long)base) overflow = 1;
        else if (!overflow) value = value * (unsigned long)base + (unsigned long)digit;
        ++p;
    }
    if (!any) { if (end) *end = (char *)text; return 0; }
    if (end) *end = (char *)p;
    if (overflow) { asteroid_errno_value = ERANGE; return negative ? LONG_MIN : LONG_MAX; }
    return negative ? (long)(0UL - value) : (long)value;
}

unsigned long strtoul(const char *text, char **end, int base) {
    const char *p = text;
    while (ascii_space((unsigned char)*p)) ++p;
    int negative = 0;
    if (*p == '+' || *p == '-') { negative = *p == '-'; ++p; }
    if ((base == 0 || base == 16) && p[0] == '0' &&
        (p[1] == 'x' || p[1] == 'X')) { base = 16; p += 2; }
    else if ((base == 0 || base == 2) && p[0] == '0' &&
             (p[1] == 'b' || p[1] == 'B')) { base = 2; p += 2; }
    else if (base == 0) base = *p == '0' ? 8 : 10;
    if (base < 2 || base > 36) { asteroid_errno_value = EINVAL; if (end) *end = (char *)text; return 0UL; }
    unsigned long value = 0UL;
    int any = 0, overflow = 0, digit;
    while ((digit = digit_value((unsigned char)*p)) >= 0 && digit < base) {
        any = 1;
        if (value > (ULONG_MAX - (unsigned long)digit) / (unsigned long)base) overflow = 1;
        else if (!overflow) value = value * (unsigned long)base + (unsigned long)digit;
        ++p;
    }
    if (!any) { if (end) *end = (char *)text; return 0UL; }
    if (end) *end = (char *)p;
    if (overflow) { asteroid_errno_value = ERANGE; return ULONG_MAX; }
    return negative ? 0UL - value : value;
}

long __isoc23_strtol(const char *text, char **end, int base) {
    return strtol(text, end, base);
}
unsigned long __isoc23_strtoul(const char *text, char **end, int base) {
    return strtoul(text, end, base);
}

static int scan_integer(const char **cursor, int base, int is_signed, int width,
                        long long *signed_value, unsigned long long *unsigned_value) {
    while (ascii_space((unsigned char)**cursor)) ++*cursor;
    const char *input = *cursor;
    char bounded[256];
    const char *parse_input = input;
    if (width > 0) {
        size_t count = 0U;
        while (count < (size_t)width && count < sizeof(bounded) - 1U &&
               input[count] != '\0') {
            bounded[count] = input[count];
            ++count;
        }
        bounded[count] = '\0';
        parse_input = bounded;
    }
    char *end = NULL;
    size_t consumed = 0U;
    if (is_signed) {
        long value = strtol(parse_input, &end, base);
        if (end == parse_input) return 0;
        *signed_value = value;
        consumed = (size_t)(end - parse_input);
    } else {
        unsigned long value = strtoul(parse_input, &end, base);
        if (end == parse_input) return 0;
        *unsigned_value = value;
        consumed = (size_t)(end - parse_input);
    }
    *cursor = input + consumed;
    return 1;
}

static int asteroid_vsscanf(const char *input, const char *format, va_list args) {
    const char *p = input;
    int assigned = 0;
    while (*format != '\0') {
        if (ascii_space((unsigned char)*format)) {
            while (ascii_space((unsigned char)*format)) ++format;
            while (ascii_space((unsigned char)*p)) ++p;
            continue;
        }
        if (*format != '%') {
            if (*p != *format) break;
            ++p; ++format; continue;
        }
        ++format;
        if (*format == '%') { if (*p != '%') break; ++p; ++format; continue; }
        int suppress = 0, width = 0, length = 0;
        if (*format == '*') { suppress = 1; ++format; }
        while (*format >= '0' && *format <= '9') {
            if (width < 100000) width = width * 10 + (*format - '0');
            ++format;
        }
        if (*format == 'h') { length = 1; ++format; if (*format == 'h') { length = 2; ++format; } }
        else if (*format == 'l') { length = 3; ++format; if (*format == 'l') { length = 4; ++format; } }
        else if (*format == 'z') { length = 5; ++format; }
        char conversion = *format++;
        if (conversion == 'c') {
            int count = width == 0 ? 1 : width;
            if (count > 256) count = 256;
            if (strlen(p) < (size_t)count) break;
            if (!suppress) { char *out = va_arg(args, char *); memcpy(out, p, (size_t)count); ++assigned; }
            p += count;
        } else if (conversion == 's') {
            while (ascii_space((unsigned char)*p)) ++p;
            int max = width == 0 || width > 255 ? 255 : width;
            int count = 0;
            while (p[count] != '\0' && !ascii_space((unsigned char)p[count]) && count < max) ++count;
            if (count == 0) break;
            if (!suppress) { char *out = va_arg(args, char *); memcpy(out, p, (size_t)count); out[count] = '\0'; ++assigned; }
            p += count;
        } else if (conversion == 'n') {
            if (!suppress) {
                int count = (int)(p - input);
                if (length == 3) *va_arg(args, long *) = count;
                else if (length == 4) *va_arg(args, long long *) = count;
                else *va_arg(args, int *) = count;
            }
        } else if (conversion == 'd' || conversion == 'i' ||
                   conversion == 'u' || conversion == 'x' ||
                   conversion == 'X' || conversion == 'o') {
            int signed_conversion = conversion == 'd' || conversion == 'i';
            int base = conversion == 'i' ? 0 :
                       (conversion == 'x' || conversion == 'X') ? 16 :
                       conversion == 'o' ? 8 : 10;
            long long sv = 0;
            unsigned long long uv = 0;
            if (!scan_integer(&p, base, signed_conversion, width, &sv, &uv)) break;
            if (!suppress) {
                if (signed_conversion) {
                    if (length == 1) *va_arg(args, short *) = (short)sv;
                    else if (length == 2) *va_arg(args, signed char *) = (signed char)sv;
                    else if (length == 3) *va_arg(args, long *) = (long)sv;
                    else if (length == 4) *va_arg(args, long long *) = sv;
                    else if (length == 5) *va_arg(args, ssize_t *) = (ssize_t)sv;
                    else *va_arg(args, int *) = (int)sv;
                } else {
                    if (length == 1) *va_arg(args, unsigned short *) = (unsigned short)uv;
                    else if (length == 2) *va_arg(args, unsigned char *) = (unsigned char)uv;
                    else if (length == 3) *va_arg(args, unsigned long *) = (unsigned long)uv;
                    else if (length == 4) *va_arg(args, unsigned long long *) = uv;
                    else if (length == 5) *va_arg(args, size_t *) = (size_t)uv;
                    else *va_arg(args, unsigned int *) = (unsigned int)uv;
                }
                ++assigned;
            }
        } else {
            break;
        }
    }
    return assigned;
}

int __isoc23_sscanf(const char *input, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int result = asteroid_vsscanf(input, format, args);
    va_end(args);
    return result;
}

int __isoc99_sscanf(const char *input, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int result = asteroid_vsscanf(input, format, args);
    va_end(args);
    return result;
}

int sscanf(const char *input, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int result = asteroid_vsscanf(input, format, args);
    va_end(args);
    return result;
}

static unsigned short asteroid_ctype_table[384];
static int asteroid_tolower_table[384];
static const unsigned short *asteroid_ctype_pointer;
static const int *asteroid_tolower_pointer;
static int asteroid_ctype_ready;

static void initialize_ctype(void) {
    if (asteroid_ctype_ready) return;
    for (int i = -128; i < 256; ++i) {
        unsigned short flags = 0U;
        int lower = i;
        if (i >= 'A' && i <= 'Z') { flags |= 0x0100U | 0x0400U | 0x0008U; lower = i + 32; }
        if (i >= 'a' && i <= 'z') flags |= 0x0200U | 0x0400U | 0x0008U;
        if (i >= '0' && i <= '9') flags |= 0x0800U | 0x0008U;
        if ((i >= '0' && i <= '9') || (i >= 'A' && i <= 'F') ||
            (i >= 'a' && i <= 'f')) flags |= 0x1000U;
        if (i == ' ' || (i >= '\t' && i <= '\r')) flags |= 0x2000U;
        if (i == ' ' || i == '\t') flags |= 0x0001U;
        if (i < 0x20 || i == 0x7f) flags |= 0x0002U;
        if (i >= 0x21 && i <= 0x7e) flags |= 0x8000U | 0x4000U;
        if (i >= 0x20 && i <= 0x7e) flags |= 0x4000U;
        if ((flags & 0x8000U) != 0U && (flags & 0x0008U) == 0U) flags |= 0x0004U;
        asteroid_ctype_table[i + 128] = flags;
        asteroid_tolower_table[i + 128] = lower;
    }
    asteroid_ctype_pointer = &asteroid_ctype_table[128];
    asteroid_tolower_pointer = &asteroid_tolower_table[128];
    asteroid_ctype_ready = 1;
}

const unsigned short int **__ctype_b_loc(void) {
    initialize_ctype();
    return (const unsigned short int **)&asteroid_ctype_pointer;
}
const int **__ctype_tolower_loc(void) {
    initialize_ctype();
    return (const int **)&asteroid_tolower_pointer;
}

static void qsort_swap(uint8_t *left, uint8_t *right, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        uint8_t temporary = left[i];
        left[i] = right[i];
        right[i] = temporary;
    }
}

static void qsort_sift_down(uint8_t *base, size_t root, size_t count,
                            size_t size,
                            int (*compare)(const void *, const void *)) {
    for (;;) {
        if (root >= count / 2U) return;
        size_t child = root * 2U + 1U;
        if (child >= count) return;
        if (child + 1U < count &&
            compare(base + child * size, base + (child + 1U) * size) < 0)
            ++child;
        if (compare(base + root * size, base + child * size) >= 0) return;
        qsort_swap(base + root * size, base + child * size, size);
        root = child;
    }
}

void qsort(void *base, size_t count, size_t size,
           int (*compare)(const void *, const void *)) {
    if (size == 0U || count < 2U ||
        count > SIZE_MAX / size) return;
    uint8_t *bytes = (uint8_t *)base;
    for (size_t start = count / 2U; start != 0U; --start)
        qsort_sift_down(bytes, start - 1U, count, size, compare);
    for (size_t end = count; end > 1U; --end) {
        qsort_swap(bytes, bytes + (end - 1U) * size, size);
        qsort_sift_down(bytes, 0U, end - 1U, size, compare);
    }
}

static int64_t syscall0(uint64_t number) {
    register uint64_t rax __asm__("rax") = number;
    __asm__ volatile ("int $0x80" : "+a"(rax) : :
                      "rcx", "r11", "memory", "cc");
    return (int64_t)rax;
}
static void syscall_exit(int32_t code) {
    register uint64_t rax __asm__("rax") = ASTEROID_SYS_EXIT;
    register uint64_t rdi __asm__("rdi") = (uint64_t)(int64_t)code;
    __asm__ volatile ("int $0x80" : "+a"(rax) : "D"(rdi) :
                      "rcx", "r11", "memory", "cc");
}

pid_t getpid(void) {
    int64_t result = syscall0(ASTEROID_SYS_GETPID);
    return result < 0 ? (pid_t)-1 : (pid_t)result;
}

void abort(void) {
    syscall_exit(127);
    for (;;) __asm__ volatile ("pause");
}

int clock_gettime(clockid_t clock_id, struct timespec *value) {
    if (clock_id == CLOCK_REALTIME) {
        asteroid_errno_value = EAGAIN;
        return -1;
    }
    if (clock_id != CLOCK_MONOTONIC
#ifdef CLOCK_MONOTONIC_RAW
        && clock_id != CLOCK_MONOTONIC_RAW
#endif
        ) { asteroid_errno_value = EINVAL; return -1; }
    int64_t ticks = syscall0(ASTEROID_SYS_TICKS);
    if (ticks < 0) { asteroid_errno_value = EIO; return -1; }
    value->tv_sec = (time_t)((uint64_t)ticks / ASTEROID_RUNTIME_TICKS_PER_SECOND);
    value->tv_nsec = (long)(((uint64_t)ticks % ASTEROID_RUNTIME_TICKS_PER_SECOND) *
                            (1000000000UL / ASTEROID_RUNTIME_TICKS_PER_SECOND));
    return 0;
}

int nanosleep(const struct timespec *request, struct timespec *remaining) {
    if (request == NULL || request->tv_sec < 0 || request->tv_nsec < 0 ||
        request->tv_nsec >= 1000000000L ||
        (uint64_t)request->tv_sec > UINT64_MAX / ASTEROID_RUNTIME_TICKS_PER_SECOND) {
        asteroid_errno_value = EINVAL; return -1;
    }
    uint64_t ticks = (uint64_t)request->tv_sec * ASTEROID_RUNTIME_TICKS_PER_SECOND;
    uint64_t fractional =
        ((uint64_t)request->tv_nsec * ASTEROID_RUNTIME_TICKS_PER_SECOND +
         999999999ULL) / 1000000000ULL;
    if (ticks > UINT64_MAX - fractional) {
        asteroid_errno_value = EINVAL;
        return -1;
    }
    ticks += fractional;
    int64_t start_value = syscall0(ASTEROID_SYS_TICKS);
    if (start_value < 0) { asteroid_errno_value = EIO; return -1; }
    uint64_t start = (uint64_t)start_value;
    while ((uint64_t)syscall0(ASTEROID_SYS_TICKS) - start < ticks)
        __asm__ volatile ("pause" : : : "memory");
    if (remaining != NULL) { remaining->tv_sec = 0; remaining->tv_nsec = 0; }
    return 0;
}

/* Wall-clock time is deliberately unavailable until the authenticated
   trusted-time service is initialized. RTC and host time are never trusted. */
int gettimeofday(struct timeval *value, void *timezone_value) {
    (void)value;
    (void)timezone_value;
    asteroid_errno_value = EAGAIN;
    return -1;
}
time_t time(time_t *result) {
    if (result != NULL) *result = (time_t)-1;
    asteroid_errno_value = EAGAIN;
    return (time_t)-1;
}

struct tm *gmtime(const time_t *value) {
    static struct tm result;
    if (value == NULL) return NULL;
    int64_t seconds = (int64_t)*value;
    if (seconds < -62167219200LL || seconds > 253402300799LL) return NULL;
    int64_t days = seconds / 86400;
    int64_t rem = seconds % 86400;
    if (rem < 0) { rem += 86400; --days; }
    int64_t z = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U;
    int64_t year = (int64_t)yoe + era * 400;
    unsigned doy = doe - (365U * yoe + yoe / 4U - yoe / 100U);
    unsigned mp = (5U * doy + 2U) / 153U;
    unsigned day = doy - (153U * mp + 2U) / 5U + 1U;
    unsigned month = mp < 10U ? mp + 3U : mp - 9U;
    year += month <= 2U;
    result.tm_year = (int)(year - 1900);
    result.tm_mon = (int)month - 1;
    result.tm_mday = (int)day;
    result.tm_hour = (int)(rem / 3600);
    result.tm_min = (int)((rem % 3600) / 60);
    result.tm_sec = (int)(rem % 60);
    int weekday = (int)((days + 4) % 7);
    if (weekday < 0) weekday += 7;
    result.tm_wday = weekday;
    int leap = (month > 2U && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0));
    static const unsigned month_days[12] =
        {31U,28U,31U,30U,31U,30U,31U,31U,30U,31U,30U,31U};
    unsigned yday = day - 1U;
    for (unsigned m = 1U; m < month; ++m)
        yday += month_days[m - 1U] + ((m == 2U && leap) ? 1U : 0U);
    result.tm_yday = (int)yday;
    result.tm_isdst = 0;
    return &result;
}

char *getenv(const char *name) { (void)name; return NULL; }
char *secure_getenv(const char *name) { (void)name; return NULL; }

DIR *opendir(const char *name) {
    (void)name; asteroid_errno_value = ENOENT; return NULL;
}
struct dirent *readdir(DIR *directory) {
    (void)directory; asteroid_errno_value = EBADF; return NULL;
}
int closedir(DIR *directory) {
    (void)directory; asteroid_errno_value = EBADF; return -1;
}
int stat(const char *path, struct stat *status) {
    (void)path; (void)status; asteroid_errno_value = ENOENT; return -1;
}

int __xpg_strerror_r(int error, char *buffer, size_t length) {
    const char *message = "Unknown error";
    switch (error) {
        case 0: message = "Success"; break;
        case EACCES: message = "Permission denied"; break;
        case EAGAIN: message = "Resource temporarily unavailable"; break;
        case EBADF: message = "Bad file descriptor"; break;
        case EFAULT: message = "Bad address"; break;
        case EINVAL: message = "Invalid argument"; break;
        case EIO: message = "Input/output error"; break;
        case ENOENT: message = "No such file or directory"; break;
        case ENOMEM: message = "Out of memory"; break;
        case EPERM: message = "Operation not permitted"; break;
        case ERANGE: message = "Result out of range"; break;
        case ENOSYS: message = "Function not implemented"; break;
    }
    size_t n = strlen(message);
    if (buffer == NULL || length == 0U) return ERANGE;
    if (n >= length) { memcpy(buffer, message, length - 1U); buffer[length - 1U] = '\0'; return ERANGE; }
    memcpy(buffer, message, n + 1U);
    return 0;
}
