#include <asteroid/random.h>

#define KEYSTREAM_ONLY
#include "chacha_private.h"

#define RANDOM_SEED_BYTES 32U
#define RANDOM_REKEY_BYTES 96U
#define RANDOM_OUTPUT_OFFSET 40U
#define RANDOM_OUTPUT_BYTES 56U

static chacha_ctx random_context;
static uint8_t random_key[RANDOM_SEED_BYTES];
static uint8_t random_nonce[8];
static uint8_t random_zeroes[RANDOM_REKEY_BYTES];
static uint8_t random_material[RANDOM_REKEY_BYTES];
static uint8_t random_output[RANDOM_OUTPUT_BYTES];
static uint32_t random_output_offset = RANDOM_OUTPUT_BYTES;
static bool random_ready;

static void secure_zero(void *buffer, uint32_t length) {
    volatile uint8_t *bytes = (volatile uint8_t *)buffer;
    for (uint32_t i = 0; i < length; ++i) bytes[i] = 0U;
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

bool asteroid_random_init(const uint64_t *seed_values, uint64_t value_count) {
    random_ready = false;
    random_output_offset = RANDOM_OUTPUT_BYTES;
    secure_zero(random_key, sizeof(random_key));
    secure_zero(random_nonce, sizeof(random_nonce));
    secure_zero(random_output, sizeof(random_output));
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

bool asteroid_random_is_ready(void) {
    return random_ready;
}

bool asteroid_random_fill(uint8_t *output, uint32_t length) {
    if (!random_ready || (length != 0U && output == 0)) return false;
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
    return true;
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
