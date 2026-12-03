#ifndef ASTEROID_ADDRESS_SPACE_H
#define ASTEROID_ADDRESS_SPACE_H

#include <stdbool.h>
#include <stdint.h>

/* Owns a PML4 and its lower-half page tables; upper-half kernel mappings are shared. */
typedef struct {
    uint64_t *root;
    uint64_t root_physical;
    bool initialized;
} asteroid_address_space_t;

bool asteroid_address_space_init(uint64_t hhdm_offset);
bool asteroid_address_space_create(asteroid_address_space_t *space);
bool asteroid_address_space_map_page(asteroid_address_space_t *space,
                                     uint64_t virtual_address,
                                     uint64_t physical_address,
                                     uint64_t flags);
bool asteroid_address_space_map_allocated_page(asteroid_address_space_t *space,
                                               uint64_t virtual_address,
                                               void *hhdm_page,
                                               uint64_t flags);
bool asteroid_address_space_unmap_page(asteroid_address_space_t *space,
                                       uint64_t virtual_address,
                                       bool free_physical_page);
uint64_t asteroid_address_space_translate(const asteroid_address_space_t *space,
                                          uint64_t virtual_address);
bool asteroid_address_space_is_user_accessible(
    const asteroid_address_space_t *space, uint64_t virtual_address);
uint64_t asteroid_address_space_root_physical(const asteroid_address_space_t *space);
bool asteroid_address_space_switch(asteroid_address_space_t *space);
bool asteroid_address_space_switch_kernel(void);
bool asteroid_address_space_destroy(asteroid_address_space_t *space,
                                    bool free_user_pages);

#endif
