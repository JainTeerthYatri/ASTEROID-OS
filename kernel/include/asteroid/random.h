#ifndef ASTEROID_RANDOM_H
#define ASTEROID_RANDOM_H

#include <stdbool.h>
#include <stdint.h>

bool asteroid_random_init(const uint64_t *seed_values, uint64_t value_count);
bool asteroid_random_is_ready(void);
bool asteroid_random_fill(uint8_t *output, uint32_t length);
bool asteroid_random_u32(uint32_t *value);

#endif
