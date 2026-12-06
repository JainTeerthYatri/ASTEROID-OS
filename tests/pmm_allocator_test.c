#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <limine.h>
#include <asteroid/pmm.h>

#define TEST_PAGE_COUNT 64U
#define TEST_RESERVED_PAGES 4U

static _Alignas(4096) uint8_t physical_memory[TEST_PAGE_COUNT * 4096U];

int main(void) {
    struct limine_memmap_entry reserved = {
        .base = 0,
        .length = TEST_RESERVED_PAGES * 4096U,
        .type = LIMINE_MEMMAP_RESERVED
    };
    struct limine_memmap_entry usable = {
        .base = TEST_RESERVED_PAGES * 4096U,
        .length = (TEST_PAGE_COUNT - TEST_RESERVED_PAGES) * 4096U,
        .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry *entries[] = { &reserved, &usable };
    struct limine_memmap_response map = {
        .revision = 0,
        .entry_count = 2,
        .entries = entries
    };
    const uint64_t hhdm_offset = (uint64_t)(uintptr_t)physical_memory;

    assert(asteroid_pmm_init(&map, hhdm_offset));

    /* Reserved firmware/low-memory pages must never become allocatable. */
    void *reserved_page = (void *)(uintptr_t)(hhdm_offset + 4096U);
    assert(!asteroid_pmm_free_page(reserved_page));
    uint64_t physical = 0;
    assert(!asteroid_pmm_virtual_to_physical(reserved_page, &physical));

    /* A usable page that has not been allocated cannot be freed either. */
    void *unallocated_page = (void *)(uintptr_t)(hhdm_offset + 7U * 4096U);
    assert(!asteroid_pmm_free_page(unallocated_page));

    void *allocated = asteroid_pmm_alloc_page();
    assert(allocated != NULL);
    assert(asteroid_pmm_virtual_to_physical(allocated, &physical));
    assert(physical >= TEST_RESERVED_PAGES * 4096U);
    assert(asteroid_pmm_free_page(allocated));
    assert(!asteroid_pmm_free_page(allocated));

    /* Both metadata bitmap pages remain permanently reserved. */
    assert(!asteroid_pmm_free_page((void *)(uintptr_t)
        (hhdm_offset + TEST_RESERVED_PAGES * 4096U)));
    assert(!asteroid_pmm_free_page((void *)(uintptr_t)
        (hhdm_offset + (TEST_RESERVED_PAGES + 1U) * 4096U)));

    puts("PMM_RESERVED_PAGE_GUARDS_OK");
    return 0;
}
