#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <asteroid/vmm.h>
#include <asteroid/pmm.h>

#define ENTRY_PRESENT (1ULL << 0)
#define ENTRY_WRITABLE (1ULL << 1)
#define ENTRY_USER (1ULL << 2)
#define ENTRY_ADDRESS 0x000FFFFFFFFFF000ULL
#define PAGE_MASK 0xFFFULL
#define ADDRESS_LIMIT (1ULL << 48)

static uint64_t hhdm_offset;
static uint64_t *pml4;
static bool initialized;

static inline uint64_t read_cr3(void) {
    uint64_t value;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(value));
    return value & ENTRY_ADDRESS;
}

static inline void invalidate_page(uint64_t address) {
    __asm__ volatile ("invlpg (%0)" : : "r"(address) : "memory");
}

static bool is_canonical(uint64_t address) {
    uint64_t upper = address >> 48;
    bool sign = ((address >> 47) & 1U) != 0;
    return sign ? upper == 0xFFFF : upper == 0;
}

static uint64_t *physical_to_table(uint64_t physical_address) {
    if (physical_address > UINT64_MAX - hhdm_offset) {
        return NULL;
    }
    return (uint64_t *)(uintptr_t)(physical_address + hhdm_offset);
}

static uint64_t *allocate_table(uint64_t *entry, uint64_t flags) {
    void *page = asteroid_pmm_alloc_page();
    if (page == NULL) {
        return NULL;
    }

    uint64_t *table = (uint64_t *)page;
    for (uint16_t i = 0; i < 512; i++) {
        table[i] = 0;
    }

    uint64_t address = (uint64_t)(uintptr_t)page - hhdm_offset;
    *entry = (address & ENTRY_ADDRESS) | ENTRY_PRESENT | ENTRY_WRITABLE |
             (flags & (ENTRY_USER | ENTRY_WRITABLE));
    return table;
}

static uint64_t *next_table(uint64_t *parent, uint16_t index, bool create,
                            uint64_t flags) {
    uint64_t entry = parent[index];

    if ((entry & ENTRY_PRESENT) == 0) {
        if (!create) {
            return NULL;
        }
        return allocate_table(&parent[index], flags);
    }

    if ((flags & ASTEROID_VMM_USER) != 0) {
        parent[index] |= ENTRY_USER;
    }
    if ((flags & ASTEROID_VMM_WRITABLE) != 0) {
        parent[index] |= ENTRY_WRITABLE;
    }

    return physical_to_table(entry & ENTRY_ADDRESS);
}

bool asteroid_vmm_init(uint64_t offset) {
    if (initialized || offset == 0) {
        return false;
    }

    hhdm_offset = offset;
    uint64_t root_physical = read_cr3();
    pml4 = physical_to_table(root_physical);
    if (pml4 == NULL) {
        return false;
    }

    initialized = true;
    return true;
}

bool asteroid_vmm_map_page(uint64_t virtual_address,
                           uint64_t physical_address,
                           uint64_t flags) {
    if (!initialized || !is_canonical(virtual_address) ||
        (virtual_address & PAGE_MASK) != 0 ||
        (physical_address & PAGE_MASK) != 0 ||
        (physical_address & ~ENTRY_ADDRESS) != 0) {
        return false;
    }

    uint16_t i4 = (uint16_t)((virtual_address >> 39) & 0x1FF);
    uint16_t i3 = (uint16_t)((virtual_address >> 30) & 0x1FF);
    uint16_t i2 = (uint16_t)((virtual_address >> 21) & 0x1FF);
    uint16_t i1 = (uint16_t)((virtual_address >> 12) & 0x1FF);

    uint64_t *pdpt = next_table(pml4, i4, true, flags);
    if (pdpt == NULL) return false;
    uint64_t *pd = next_table(pdpt, i3, true, flags);
    if (pd == NULL) return false;
    uint64_t *pt = next_table(pd, i2, true, flags);
    if (pt == NULL) return false;

    if ((pt[i1] & ENTRY_PRESENT) != 0) {
        return false;
    }

    uint64_t entry_flags = flags | ENTRY_PRESENT;
    entry_flags &= ~ENTRY_ADDRESS;
    pt[i1] = (physical_address & ENTRY_ADDRESS) | entry_flags;
    invalidate_page(virtual_address);
    return true;
}

bool asteroid_vmm_unmap_page(uint64_t virtual_address) {
    if (!initialized || !is_canonical(virtual_address) ||
        (virtual_address & PAGE_MASK) != 0) {
        return false;
    }

    uint16_t i4 = (uint16_t)((virtual_address >> 39) & 0x1FF);
    uint16_t i3 = (uint16_t)((virtual_address >> 30) & 0x1FF);
    uint16_t i2 = (uint16_t)((virtual_address >> 21) & 0x1FF);
    uint16_t i1 = (uint16_t)((virtual_address >> 12) & 0x1FF);

    uint64_t *pdpt = next_table(pml4, i4, false, 0);
    if (pdpt == NULL) return false;
    uint64_t *pd = next_table(pdpt, i3, false, 0);
    if (pd == NULL) return false;
    uint64_t *pt = next_table(pd, i2, false, 0);
    if (pt == NULL || (pt[i1] & ENTRY_PRESENT) == 0) return false;

    pt[i1] = 0;
    invalidate_page(virtual_address);
    return true;
}

bool asteroid_vmm_is_user_accessible(uint64_t virtual_address) {
    if (!initialized || !is_canonical(virtual_address)) return false;

    uint16_t i4 = (uint16_t)((virtual_address >> 39) & 0x1FF);
    uint16_t i3 = (uint16_t)((virtual_address >> 30) & 0x1FF);
    uint16_t i2 = (uint16_t)((virtual_address >> 21) & 0x1FF);
    uint16_t i1 = (uint16_t)((virtual_address >> 12) & 0x1FF);

    uint64_t e4 = pml4[i4];
    if ((e4 & (ENTRY_PRESENT | ENTRY_USER)) != (ENTRY_PRESENT | ENTRY_USER)) return false;
    uint64_t *pdpt = physical_to_table(e4 & ENTRY_ADDRESS);
    if (pdpt == NULL) return false;

    uint64_t e3 = pdpt[i3];
    if ((e3 & (ENTRY_PRESENT | ENTRY_USER)) != (ENTRY_PRESENT | ENTRY_USER)) return false;
    uint64_t *pd = physical_to_table(e3 & ENTRY_ADDRESS);
    if (pd == NULL) return false;

    uint64_t e2 = pd[i2];
    if ((e2 & (ENTRY_PRESENT | ENTRY_USER)) != (ENTRY_PRESENT | ENTRY_USER)) return false;
    uint64_t *pt = physical_to_table(e2 & ENTRY_ADDRESS);
    if (pt == NULL) return false;

    uint64_t e1 = pt[i1];
    return (e1 & (ENTRY_PRESENT | ENTRY_USER)) == (ENTRY_PRESENT | ENTRY_USER);
}

uint64_t asteroid_vmm_translate(uint64_t virtual_address) {
    if (!initialized || !is_canonical(virtual_address)) {
        return 0;
    }

    uint16_t i4 = (uint16_t)((virtual_address >> 39) & 0x1FF);
    uint16_t i3 = (uint16_t)((virtual_address >> 30) & 0x1FF);
    uint16_t i2 = (uint16_t)((virtual_address >> 21) & 0x1FF);
    uint16_t i1 = (uint16_t)((virtual_address >> 12) & 0x1FF);

    uint64_t *pdpt = next_table(pml4, i4, false, 0);
    if (pdpt == NULL) return 0;
    uint64_t *pd = next_table(pdpt, i3, false, 0);
    if (pd == NULL) return 0;
    uint64_t *pt = next_table(pd, i2, false, 0);
    if (pt == NULL || (pt[i1] & ENTRY_PRESENT) == 0) return 0;

    return (pt[i1] & ENTRY_ADDRESS) | (virtual_address & PAGE_MASK);
}
