#ifndef ASTEROID_RANDOM_H
#define ASTEROID_RANDOM_H

#include <stdbool.h>
#include <stdint.h>

/* Deterministic seed entry is available only in explicitly marked host tests. */
#ifdef ASTEROID_RANDOM_TESTING
bool asteroid_random_init(const uint64_t *seed_values, uint64_t value_count);
bool asteroid_random_test_reseed(const uint64_t *seed_values, uint64_t value_count);
#endif
/* Production boot path: mixes Limine seed values with CPU RDSEED output. */
bool asteroid_random_init_boot(const uint64_t *boot_values, uint64_t value_count);
/* Refreshes the live generator from fresh RDSEED output; failure disables it. */
bool asteroid_random_reseed_boot(void);
bool asteroid_random_is_ready(void);
bool asteroid_random_fill(uint8_t *output, uint32_t length);
bool asteroid_random_u32(uint32_t *value);

#endif
