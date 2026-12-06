#include <asteroid/random.h>
#include <stddef.h>

#define KEYSTREAM_ONLY
#include "chacha_private.h"

#define RANDOM_SEED_BYTES 32U
#define RANDOM_REKEY_BYTES 96U
#define RANDOM_OUTPUT_OFFSET 44U
#define RANDOM_OUTPUT_BYTES 52U
#define RANDOM_RESEED_INTERVAL_BYTES (1024U * 1024U)

static chacha_ctx random_context;
static uint8_t random_key[RANDOM_SEED_BYTES];
static uint8_t random_nonce[12];
static uint8_t random_zeroes[RANDOM_REKEY_BYTES];
static uint8_t random_material[RANDOM_REKEY_BYTES];
static uint8_t random_output[RANDOM_OUTPUT_BYTES];
static uint32_t random_output_offset = RANDOM_OUTPUT_BYTES;
static bool random_ready;
static uint64_t random_bytes_since_reseed;

static uint64_t random_irq_save_disable(void) {
#ifdef ASTEROID_RANDOM_TESTING
    return 0U;
#else
    uint64_t flags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
    return flags;
#endif
}

static void random_irq_restore(uint64_t flags) {
#ifndef ASTEROID_RANDOM_TESTING
    if ((flags & (1ULL << 9)) != 0U)
        __asm__ volatile ("sti" : : : "memory");
#else
    (void)flags;
#endif
}

static bool cpu_supports_rdseed(void) {
    uint32_t max_leaf = 0U, ebx = 0U, ecx = 0U, edx = 0U;
    __asm__ volatile ("cpuid"
        : "=a"(max_leaf), "=b"(ebx), "=c"(ecx), "=d"(edx)
        : "a"(0U), "c"(0U));
    (void)ebx; (void)ecx; (void)edx;
    if (max_leaf < 7U) return false;
    uint32_t leaf = 7U;
    ecx = 0U;
    __asm__ volatile ("cpuid"
        : "+a"(leaf), "=b"(ebx), "+c"(ecx), "=d"(edx));
    (void)ecx; (void)edx;
    return (ebx & (1U << 18)) != 0U;
}

static bool rdseed64(uint64_t *value) {
    if (value == 0) return false;
    for (uint32_t attempt = 0; attempt < 32U; ++attempt) {
        uint64_t candidate = 0U;
        uint8_t success = 0U;
        __asm__ volatile ("rdseed %0; setc %1"
            : "=&r"(candidate), "=qm"(success) : : "cc");
        if (success != 0U) {
            *value = candidate;
            return true;
        }
    }
    return false;
}

static void secure_zero(void *buffer, uint32_t length) {
    volatile uint8_t *bytes = (volatile uint8_t *)buffer;
    for (uint32_t i = 0; i < length; ++i) bytes[i] = 0U;
}

static bool rdseed_collect(uint64_t values[4]) {
    if (values == NULL || !cpu_supports_rdseed()) return false;
    for (uint32_t i = 0; i < 4U; ++i) {
        if (!rdseed64(&values[i]) || values[i] == 0U) {
            secure_zero(values, 4U * (uint32_t)sizeof(values[0]));
            return false;
        }
        for (uint32_t previous = 0; previous < i; ++previous) {
            if (values[i] == values[previous]) {
                secure_zero(values, 4U * (uint32_t)sizeof(values[0]));
                return false;
            }
        }
    }
    return true;
}

static void random_rekey(void) {
    chacha_encrypt_bytes(&random_context, random_zeroes,
                         random_material, RANDOM_REKEY_BYTES);
    for (uint32_t i = 0; i < RANDOM_SEED_BYTES; ++i)
        random_key[i] = random_material[i];
    for (uint32_t i = 0; i < sizeof(random_nonce); ++i)
        random_nonce[i] = random_material[RANDOM_SEED_BYTES + i];
    for (uint32_t i = 0; i < RANDOM_OUTPUT_BYTES; ++i)
        random_output[i] = random_material[RANDOM_OUTPUT_OFFSET + i];
    chacha_keysetup(&random_context, random_key, 256U);
    chacha_ivsetup(&random_context, random_nonce);
    random_output_offset = 0U;
    secure_zero(random_material, sizeof(random_material));
}

static bool random_init_seed(const uint64_t *seed_values, uint64_t value_count) {
    random_ready = false;
    random_output_offset = RANDOM_OUTPUT_BYTES;
    random_bytes_since_reseed = 0U;
    secure_zero(random_key, sizeof(random_key));
    secure_zero(random_nonce, sizeof(random_nonce));
    secure_zero(random_output, sizeof(random_output));
    secure_zero(random_material, sizeof(random_material));
    secure_zero(&random_context, sizeof(random_context));
    if (seed_values == 0 || value_count < 4U) return false;

    bool nonzero = false;
    for (uint32_t i = 0; i < RANDOM_SEED_BYTES; ++i) {
        uint64_t word = seed_values[i / 8U];
        uint8_t byte = (uint8_t)(word >> ((i % 8U) * 8U));
        random_key[i] = byte;
        if (byte != 0U) nonzero = true;
    }
    if (!nonzero) {
        secure_zero(random_key, sizeof(random_key));
        return false;
    }

    chacha_keysetup(&random_context, random_key, 256U);
    chacha_ivsetup(&random_context, random_nonce);
    random_ready = true;

    /* Discard the first output block and rekey before exposing random bytes. */
    random_rekey();
    random_output_offset = RANDOM_OUTPUT_BYTES;
    return true;
}

bool asteroid_random_init_boot(const uint64_t *boot_values,
                               uint64_t value_count) {
    uint64_t flags = random_irq_save_disable();
    /* Clear any prior state before attempting a fresh, fail-closed seed. */
    (void)random_init_seed(0, 0U);
    if (boot_values == 0 || value_count < 4U || !cpu_supports_rdseed()) {
        random_irq_restore(flags);
        return false;
    }

    uint64_t hardware[4] = {0U, 0U, 0U, 0U};
    uint64_t combined[4] = {0U, 0U, 0U, 0U};
    bool ok = rdseed_collect(hardware);
    for (uint32_t i = 0; ok && i < 4U; ++i)
        combined[i] = boot_values[i] ^ hardware[i];
    if (ok) ok = random_init_seed(combined, 4U);
    secure_zero(hardware, sizeof(hardware));
    secure_zero(combined, sizeof(combined));
    random_irq_restore(flags);
    return ok;
}

#ifdef ASTEROID_RANDOM_TESTING
bool asteroid_random_init(const uint64_t *seed_values, uint64_t value_count) {
    return random_init_seed(seed_values, value_count);
}
#endif

static void random_fail_closed(void) {
    random_ready = false;
    random_output_offset = RANDOM_OUTPUT_BYTES;
    random_bytes_since_reseed = 0U;
    secure_zero(random_key, sizeof(random_key));
    secure_zero(random_nonce, sizeof(random_nonce));
    secure_zero(random_output, sizeof(random_output));
    secure_zero(random_material, sizeof(random_material));
    secure_zero(&random_context, sizeof(random_context));
}

static bool random_reseed_material(const uint8_t entropy[RANDOM_SEED_BYTES]) {
    if (!random_ready || entropy == 0) return false;
    bool nonzero = false;
    for (uint32_t i = 0; i < RANDOM_SEED_BYTES; ++i)
        if (entropy[i] != 0U) nonzero = true;
    if (!nonzero) return false;

    /* Mix fresh source output into both key and nonce before restarting the
       generator. A failed source acquisition never leaves stale output usable. */
    for (uint32_t i = 0; i < RANDOM_SEED_BYTES; ++i)
        random_key[i] ^= entropy[i];
    for (uint32_t i = 0; i < sizeof(random_nonce); ++i)
        random_nonce[i] ^= entropy[(i + RANDOM_OUTPUT_OFFSET) % RANDOM_SEED_BYTES];

    secure_zero(random_output, sizeof(random_output));
    secure_zero(random_material, sizeof(random_material));
    secure_zero(&random_context, sizeof(random_context));
    chacha_keysetup(&random_context, random_key, 256U);
    chacha_ivsetup(&random_context, random_nonce);
    random_output_offset = RANDOM_OUTPUT_BYTES;
    random_bytes_since_reseed = 0U;
    random_ready = true;
    random_rekey();
    /* Discard the rekey buffer; no pre-reseed bytes are returned. */
    secure_zero(random_output, sizeof(random_output));
    random_output_offset = RANDOM_OUTPUT_BYTES;
    return true;
}

static bool random_reseed_boot_locked(void) {
    if (!random_ready) return false;
    uint64_t hardware[4] = {0U, 0U, 0U, 0U};
    uint8_t entropy[RANDOM_SEED_BYTES];
    bool ok = rdseed_collect(hardware);
    for (uint32_t i = 0; ok && i < 4U; ++i) {
        for (uint32_t j = 0; j < 8U; ++j)
            entropy[i * 8U + j] = (uint8_t)(hardware[i] >> (j * 8U));
    }
    if (ok) ok = random_reseed_material(entropy);
    secure_zero(hardware, sizeof(hardware));
    secure_zero(entropy, sizeof(entropy));
    if (!ok) random_fail_closed();
    return ok;
}

bool asteroid_random_reseed_boot(void) {
    uint64_t flags = random_irq_save_disable();
    bool ok = random_reseed_boot_locked();
    random_irq_restore(flags);
    return ok;
}

#ifdef ASTEROID_RANDOM_TESTING
bool asteroid_random_test_reseed(const uint64_t *seed_values, uint64_t value_count) {
    if (!random_ready || seed_values == 0 || value_count < 4U) return false;
    uint8_t entropy[RANDOM_SEED_BYTES];
    for (uint32_t i = 0; i < RANDOM_SEED_BYTES; ++i)
        entropy[i] = (uint8_t)(seed_values[i / 8U] >> ((i % 8U) * 8U));
    bool ok = random_reseed_material(entropy);
    secure_zero(entropy, sizeof(entropy));
    return ok;
}
#endif

bool asteroid_random_is_ready(void) {
    uint64_t flags = random_irq_save_disable();
    bool ready = random_ready;
    random_irq_restore(flags);
    return ready;
}

static bool random_fill_locked(uint8_t *output, uint32_t length) {
    if (!random_ready || (length != 0U && output == 0)) return false;
    if ((uint64_t)length > RANDOM_RESEED_INTERVAL_BYTES) return false;
    if ((uint64_t)length > RANDOM_RESEED_INTERVAL_BYTES -
        random_bytes_since_reseed && !random_reseed_boot_locked())
        return false;
    uint32_t written = 0U;
    while (written < length) {
        if (random_output_offset >= RANDOM_OUTPUT_BYTES) random_rekey();
        uint32_t available = RANDOM_OUTPUT_BYTES - random_output_offset;
        uint32_t remaining = length - written;
        uint32_t count = available < remaining ? available : remaining;
        for (uint32_t i = 0; i < count; ++i)
            output[written + i] = random_output[random_output_offset + i];
        secure_zero(random_output + random_output_offset, count);
        random_output_offset += count;
        written += count;
    }
    random_bytes_since_reseed += length;
    return true;
}

bool asteroid_random_fill(uint8_t *output, uint32_t length) {
    uint64_t flags = random_irq_save_disable();
    bool ok = random_fill_locked(output, length);
    random_irq_restore(flags);
    return ok;
}

bool asteroid_random_u32(uint32_t *value) {
    if (value == 0) return false;
    uint8_t bytes[4];
    if (!asteroid_random_fill(bytes, sizeof(bytes))) return false;
    *value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
             ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
    secure_zero(bytes, sizeof(bytes));
    return true;
}
