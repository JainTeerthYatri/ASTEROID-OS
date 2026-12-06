#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define ASTEROID_RANDOM_TESTING 1
#include <asteroid/random.h>
#define KEYSTREAM_ONLY
#include "chacha_private.h"

static void test_rfc8439_chacha20_block(void) {
    static const uint8_t key[32] = {
        0x00U,0x01U,0x02U,0x03U,0x04U,0x05U,0x06U,0x07U,
        0x08U,0x09U,0x0AU,0x0BU,0x0CU,0x0DU,0x0EU,0x0FU,
        0x10U,0x11U,0x12U,0x13U,0x14U,0x15U,0x16U,0x17U,
        0x18U,0x19U,0x1AU,0x1BU,0x1CU,0x1DU,0x1EU,0x1FU
    };
    static const uint8_t nonce[12] = {
        0x00U,0x00U,0x00U,0x09U,0x00U,0x00U,0x00U,0x4AU,
        0x00U,0x00U,0x00U,0x00U
    };
    static const uint8_t expected[64] = {
        0x10U,0xF1U,0xE7U,0xE4U,0xD1U,0x3BU,0x59U,0x15U,
        0x50U,0x0FU,0xDDU,0x1FU,0xA3U,0x20U,0x71U,0xC4U,
        0xC7U,0xD1U,0xF4U,0xC7U,0x33U,0xC0U,0x68U,0x03U,
        0x04U,0x22U,0xAAU,0x9AU,0xC3U,0xD4U,0x6CU,0x4EU,
        0xD2U,0x82U,0x64U,0x46U,0x07U,0x9FU,0xAAU,0x09U,
        0x14U,0xC2U,0xD7U,0x05U,0xD9U,0x8BU,0x02U,0xA2U,
        0xB5U,0x12U,0x9CU,0xD1U,0xDEU,0x16U,0x4EU,0xB9U,
        0xCBU,0xD0U,0x83U,0xE8U,0xA2U,0x50U,0x3CU,0x4EU
    };
    uint8_t zeroes[64] = {0U};
    uint8_t output[64] = {0U};
    chacha_ctx context;
    chacha_keysetup(&context, key, 256U);
    chacha_ivsetup(&context, nonce);
    context.input[12] = 1U;
    chacha_encrypt_bytes(&context, zeroes, output, sizeof(output));
    assert(memcmp(output, expected, sizeof(expected)) == 0);
}

int main(void) {
    test_rfc8439_chacha20_block();
    static const uint64_t seed_a[4] = {
        0x0123456789ABCDEFULL, 0xFEDCBA9876543210ULL,
        0x0F1E2D3C4B5A6978ULL, 0x8877665544332211ULL
    };
    static const uint64_t seed_b[4] = {
        0x0123456789ABCDEEULL, 0xFEDCBA9876543210ULL,
        0x0F1E2D3C4B5A6978ULL, 0x8877665544332211ULL
    };
    static const uint64_t zero_seed[4] = {0U,0U,0U,0U};
    uint8_t first[64], replay[64], next[64], different[64];
    uint32_t word = 0U;

    assert(!asteroid_random_init(0, 0U));
    assert(!asteroid_random_is_ready());
    assert(!asteroid_random_fill(first, sizeof(first)));
    assert(!asteroid_random_init(zero_seed, 4U));
    assert(!asteroid_random_is_ready());

    assert(asteroid_random_init(seed_a, 4U));
    assert(asteroid_random_is_ready());
    assert(asteroid_random_fill(first, sizeof(first)));
    assert(asteroid_random_fill(next, sizeof(next)));
    assert(memcmp(first, next, sizeof(first)) != 0);

    assert(asteroid_random_init(seed_a, 4U));
    assert(asteroid_random_fill(replay, sizeof(replay)));
    assert(memcmp(first, replay, sizeof(first)) == 0);

    assert(asteroid_random_init(seed_b, 4U));
    assert(asteroid_random_fill(different, sizeof(different)));
    assert(memcmp(first, different, sizeof(first)) != 0);

    assert(asteroid_random_u32(&word));
    assert(!asteroid_random_test_reseed(seed_a, 3U));
    assert(!asteroid_random_test_reseed(zero_seed, 4U));
    assert(asteroid_random_is_ready());
    assert(asteroid_random_test_reseed(seed_b, 4U));
    assert(asteroid_random_is_ready());
    assert(asteroid_random_fill(different, sizeof(different)));
    assert(memcmp(first, different, sizeof(first)) != 0);
    assert(!asteroid_random_fill(0, 1U));
    assert(asteroid_random_fill(0, 0U));
    puts("ASTEROID ChaCha20 RFC 8439 and seeded RNG tests: PASS");
    return 0;
}
