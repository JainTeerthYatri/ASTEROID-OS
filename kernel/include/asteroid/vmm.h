#ifndef ASTEROID_VMM_H
#define ASTEROID_VMM_H

#include <stdint.h>
#include <stdbool.h>

#define ASTEROID_VMM_PAGE_SIZE 4096ULL

#define ASTEROID_VMM_PRESENT  (1ULL << 0)
#define ASTEROID_VMM_WRITABLE (1ULL << 1)
#define ASTEROID_VMM_USER     (1ULL << 2)
#define ASTEROID_VMM_WRITE_THROUGH (1ULL << 3)
#define ASTEROID_VMM_CACHE_DISABLE (1ULL << 4)
#define ASTEROID_VMM_NO_EXECUTE (1ULL << 63)

bool asteroid_vmm_init(uint64_t hhdm_offset);
bool asteroid_vmm_map_page(uint64_t virtual_address,
                           uint64_t physical_address,
                           uint64_t flags);
bool asteroid_vmm_unmap_page(uint64_t virtual_address);
uint64_t asteroid_vmm_translate(uint64_t virtual_address);
bool asteroid_vmm_is_user_accessible(uint64_t virtual_address);

#endif
