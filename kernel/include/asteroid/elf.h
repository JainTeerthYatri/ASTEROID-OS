#ifndef ASTEROID_ELF_H
#define ASTEROID_ELF_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/address_space.h>
bool asteroid_elf64_load(asteroid_address_space_t *space, const void *image,
                         size_t image_size, uintptr_t *entry_out);
#endif
