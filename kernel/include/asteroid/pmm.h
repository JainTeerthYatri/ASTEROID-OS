#ifndef ASTEROID_PMM_H
#define ASTEROID_PMM_H

struct limine_memmap_response;

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define ASTEROID_PAGE_SIZE 4096ULL

bool asteroid_pmm_init(const struct limine_memmap_response *memory_map,
                       uint64_t hhdm_offset);
void *asteroid_pmm_alloc_page(void);
bool asteroid_pmm_free_page(void *virtual_address);
bool asteroid_pmm_virtual_to_physical(const void *virtual_address,
                                         uint64_t *physical_address);
uint64_t asteroid_pmm_total_pages(void);
uint64_t asteroid_pmm_free_pages(void);

#endif
