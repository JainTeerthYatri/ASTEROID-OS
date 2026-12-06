#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <asteroid/pmm.h>
#include <limine.h>

#define PAGE_SHIFT 12U
#define BITMAP_ALLOCATED 1U

static uint8_t *page_bitmap;
static uint8_t *usable_page_bitmap;
static uint64_t bitmap_page_count;
static uint64_t highest_page;
static uint64_t total_page_count;
static uint64_t free_page_count;
static uint64_t physical_bitmap_base;
static uint64_t direct_map_offset;
static bool initialized;

static inline void bitmap_set(uint64_t page) {
    page_bitmap[page >> 3] |= (uint8_t)(1U << (page & 7U));
}

static inline void bitmap_clear(uint64_t page) {
    page_bitmap[page >> 3] &= (uint8_t)~(1U << (page & 7U));
}

static inline bool bitmap_test(uint64_t page) {
    return (page_bitmap[page >> 3] & (uint8_t)(1U << (page & 7U))) != 0;
}

static inline void usable_bitmap_set(uint64_t page) {
    usable_page_bitmap[page >> 3] |= (uint8_t)(1U << (page & 7U));
}

static inline bool usable_bitmap_test(uint64_t page) {
    return (usable_page_bitmap[page >> 3] & (uint8_t)(1U << (page & 7U))) != 0;
}

static bool align_up_page(uint64_t value, uint64_t *aligned) {
    if (aligned == NULL ||
        value > UINT64_MAX - (ASTEROID_PAGE_SIZE - 1U)) {
        return false;
    }
    *aligned = (value + ASTEROID_PAGE_SIZE - 1U) &
               ~(uint64_t)(ASTEROID_PAGE_SIZE - 1U);
    return true;
}

bool asteroid_pmm_init(const struct limine_memmap_response *memory_map,
                       uint64_t hhdm_offset) {
    if (initialized || memory_map == NULL || memory_map->entries == NULL ||
        memory_map->entry_count == 0) {
        return false;
    }

    uint64_t highest_address = 0;
    for (uint64_t i = 0; i < memory_map->entry_count; i++) {
        const struct limine_memmap_entry *entry = memory_map->entries[i];
        if (entry == NULL || entry->length > UINT64_MAX - entry->base) {
            return false;
        }
        uint64_t end = entry->base + entry->length;
        if (end > highest_address) {
            highest_address = end;
        }
    }

    if (highest_address > UINT64_MAX - (ASTEROID_PAGE_SIZE - 1U)) {
        return false;
    }
    highest_page = (highest_address + ASTEROID_PAGE_SIZE - 1U) >> PAGE_SHIFT;
    if (highest_page == 0 || highest_page > UINT64_MAX - 7U) {
        return false;
    }

    uint64_t bitmap_bytes = (highest_page + 7) / 8;
    bitmap_page_count = (bitmap_bytes + ASTEROID_PAGE_SIZE - 1) / ASTEROID_PAGE_SIZE;
    if (bitmap_page_count == 0 || bitmap_page_count > UINT64_MAX / ASTEROID_PAGE_SIZE) {
        return false;
    }

    uint64_t bitmap_bytes_rounded = bitmap_page_count * ASTEROID_PAGE_SIZE;
    if (bitmap_bytes_rounded > UINT64_MAX / 2U) {
        return false;
    }
    uint64_t bitmap_storage_bytes = bitmap_bytes_rounded * 2U;
    uint64_t bitmap_physical = UINT64_MAX;

    for (uint64_t i = 0; i < memory_map->entry_count; i++) {
        const struct limine_memmap_entry *entry = memory_map->entries[i];
        if (entry == NULL || entry->type != LIMINE_MEMMAP_USABLE ||
            entry->length < bitmap_storage_bytes ||
            entry->length > UINT64_MAX - entry->base) {
            continue;
        }
        uint64_t candidate;
        uint64_t end = entry->base + entry->length;
        if (align_up_page(entry->base, &candidate) && candidate <= end &&
            bitmap_storage_bytes <= end - candidate) {
            bitmap_physical = candidate;
            break;
        }
    }

    if (bitmap_physical == UINT64_MAX ||
        bitmap_physical > UINT64_MAX - hhdm_offset ||
        bitmap_storage_bytes > UINT64_MAX - (bitmap_physical + hhdm_offset)) {
        return false;
    }

    direct_map_offset = hhdm_offset;
    physical_bitmap_base = bitmap_physical;
    page_bitmap = (uint8_t *)(uintptr_t)(bitmap_physical + direct_map_offset);
    usable_page_bitmap = page_bitmap + bitmap_bytes_rounded;

    for (uint64_t i = 0; i < bitmap_bytes_rounded; i++) {
        page_bitmap[i] = 0xFF;
        usable_page_bitmap[i] = 0;
    }

    total_page_count = 0;
    free_page_count = 0;

    for (uint64_t i = 0; i < memory_map->entry_count; i++) {
        const struct limine_memmap_entry *entry = memory_map->entries[i];
        if (entry == NULL || entry->type != LIMINE_MEMMAP_USABLE) {
            continue;
        }

        uint64_t first_page = (entry->base >> PAGE_SHIFT) +
            ((entry->base & (ASTEROID_PAGE_SIZE - 1U)) != 0 ? 1U : 0U);
        uint64_t end_address = entry->base + entry->length;
        uint64_t end_page = end_address >> PAGE_SHIFT;

        if (end_page > highest_page) {
            end_page = highest_page;
        }

        for (uint64_t page = first_page; page < end_page; page++) {
            usable_bitmap_set(page);
            if (bitmap_test(page)) {
                bitmap_clear(page);
                free_page_count++;
            }
        }
    }

    uint64_t bitmap_first_page = physical_bitmap_base >> PAGE_SHIFT;
    for (uint64_t i = 0; i < bitmap_page_count * 2U; i++) {
        uint64_t page = bitmap_first_page + i;
        if (!bitmap_test(page)) {
            bitmap_set(page);
            free_page_count--;
        }
    }

    total_page_count = free_page_count;
    initialized = true;
    return true;
}

void *asteroid_pmm_alloc_page(void) {
    if (!initialized || free_page_count == 0) {
        return NULL;
    }

    for (uint64_t page = 1; page < highest_page; page++) {
        if (!bitmap_test(page)) {
            bitmap_set(page);
            free_page_count--;
            uint64_t physical = page << PAGE_SHIFT;
            if (physical > UINT64_MAX - direct_map_offset) {
                bitmap_clear(page);
                free_page_count++;
                return NULL;
            }
            return (void *)(uintptr_t)(physical + direct_map_offset);
        }
    }

    return NULL;
}

bool asteroid_pmm_free_page(void *virtual_address) {
    if (!initialized || virtual_address == NULL) {
        return false;
    }

    uint64_t address = (uint64_t)(uintptr_t)virtual_address;
    if (address < direct_map_offset) {
        return false;
    }

    uint64_t physical = address - direct_map_offset;
    if ((physical & (ASTEROID_PAGE_SIZE - 1)) != 0) {
        return false;
    }

    uint64_t page = physical >> PAGE_SHIFT;
    if (page == 0 || page >= highest_page || !usable_bitmap_test(page) ||
        !bitmap_test(page)) {
        return false;
    }

    uint64_t bitmap_first_page = physical_bitmap_base >> PAGE_SHIFT;
    if (page >= bitmap_first_page &&
        page - bitmap_first_page < bitmap_page_count * 2U) {
        return false;
    }

    bitmap_clear(page);
    free_page_count++;
    return true;
}

bool asteroid_pmm_virtual_to_physical(const void *virtual_address,
                                             uint64_t *physical_address) {
    if (!initialized || virtual_address == NULL || physical_address == NULL)
        return false;
    uint64_t address = (uint64_t)(uintptr_t)virtual_address;
    if (address < direct_map_offset) return false;
    uint64_t physical = address - direct_map_offset;
    uint64_t page = physical >> PAGE_SHIFT;
    if (page == 0U || page >= highest_page || !usable_bitmap_test(page) ||
        !bitmap_test(page)) return false;
    *physical_address = physical;
    return true;
}

uint64_t asteroid_pmm_total_pages(void) {
    return initialized ? total_page_count : 0;
}

uint64_t asteroid_pmm_free_pages(void) {
    return initialized ? free_page_count : 0;
}
