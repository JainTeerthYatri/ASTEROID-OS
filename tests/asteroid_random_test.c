#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <asteroid/random.h>

int main(void) {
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
    assert(word != 0U);
    assert(!asteroid_random_fill(0, 1U));
    assert(asteroid_random_fill(0, 0U));
    puts("ASTEROID ChaCha20 CSPRNG tests: PASS");
    return 0;
}
