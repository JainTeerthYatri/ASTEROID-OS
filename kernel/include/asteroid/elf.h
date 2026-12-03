#ifndef ASTEROID_ELF_H
#define ASTEROID_ELF_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/address_space.h>
#define ASTEROID_ELF_MAX_ARGS 16U
#define ASTEROID_ELF_MAX_ENVS 16U
bool asteroid_elf64_load(asteroid_address_space_t *space, const void *image,
                         size_t image_size, uintptr_t *entry_out);
bool asteroid_elf64_load_with_args(asteroid_address_space_t *space,
                                   const void *image, size_t image_size,
                                   const char *const argv[],
                                   const char *const envp[],
                                   uintptr_t *entry_out,
                                   uintptr_t *stack_out);
#endif
