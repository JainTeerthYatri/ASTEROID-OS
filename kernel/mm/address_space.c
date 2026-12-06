#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <asteroid/address_space.h>
#include <asteroid/pmm.h>
#include <asteroid/vmm.h>

#define ENTRY_PRESENT  (1ULL << 0)
#define ENTRY_WRITABLE (1ULL << 1)
#define ENTRY_USER     (1ULL << 2)
#define ENTRY_ADDRESS  0x000FFFFFFFFFF000ULL
#define PAGE_MASK      0xFFFULL
#define USER_TOP       0x0000800000000000ULL
#define KERNEL_PML4_FIRST 256U

static uint64_t hhdm_offset;
static uint64_t kernel_root_physical;
static uint64_t *kernel_root;
static bool initialized;

static inline uint64_t read_cr3(void) {
    uint64_t value;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(value));
    return value & ENTRY_ADDRESS;
}

static inline void write_cr3(uint64_t physical) {
    __asm__ volatile ("mov %0, %%cr3" : : "r"(physical) : "memory");
}

static uint64_t *physical_to_table(uint64_t physical) {
    if (physical > UINT64_MAX - hhdm_offset) return NULL;
    return (uint64_t *)(uintptr_t)(physical + hhdm_offset);
}

static bool valid_user_page(uint64_t address) {
    return address < USER_TOP && (address & PAGE_MASK) == 0;
}

static uint64_t *allocate_table(uint64_t *entry) {
    uint64_t *table = (uint64_t *)asteroid_pmm_alloc_page();
    if (table == NULL) return NULL;
    for (uint32_t i = 0; i < 512U; i++) table[i] = 0;
    uint64_t physical = (uint64_t)(uintptr_t)table - hhdm_offset;
    *entry = (physical & ENTRY_ADDRESS) |
             ENTRY_PRESENT | ENTRY_WRITABLE | ENTRY_USER;
    return table;
}

static uint64_t *get_child(uint64_t *parent, uint16_t index, bool create) {
    uint64_t entry = parent[index];
    if ((entry & ENTRY_PRESENT) == 0) {
        if (!create) return NULL;
        return allocate_table(&parent[index]);
    }
    if ((entry & ENTRY_USER) == 0) return NULL;
    parent[index] |= ENTRY_USER | ENTRY_WRITABLE;
    return physical_to_table(entry & ENTRY_ADDRESS);
}

bool asteroid_address_space_init(uint64_t offset) {
    if (initialized || offset == 0) return false;
    hhdm_offset = offset;
    kernel_root_physical = read_cr3();
    kernel_root = physical_to_table(kernel_root_physical);
    if (kernel_root == NULL) return false;
    initialized = true;
    return true;
}

bool asteroid_address_space_create(asteroid_address_space_t *space) {
    if (!initialized || space == NULL || space->initialized) return false;
    uint64_t *root = (uint64_t *)asteroid_pmm_alloc_page();
    if (root == NULL) return false;
    for (uint32_t i = 0; i < 512U; i++) root[i] = 0;

    /* Share supervisor kernel mappings, but never inherit another process's
       lower-half user mappings. */
    for (uint32_t i = KERNEL_PML4_FIRST; i < 512U; i++)
        root[i] = kernel_root[i];

    space->root = root;
    space->root_physical = (uint64_t)(uintptr_t)root - hhdm_offset;
    space->initialized = true;
    return true;
}

bool asteroid_address_space_map_page(asteroid_address_space_t *space,
                                     uint64_t virtual_address,
                                     uint64_t physical_address,
                                     uint64_t flags) {
    if (!initialized || space == NULL || !space->initialized ||
        !valid_user_page(virtual_address) ||
        (physical_address & PAGE_MASK) != 0 ||
        (physical_address & ~ENTRY_ADDRESS) != 0 ||
        (flags & ASTEROID_VMM_USER) == 0) return false;

    uint16_t i4 = (uint16_t)((virtual_address >> 39) & 0x1FFU);
    uint16_t i3 = (uint16_t)((virtual_address >> 30) & 0x1FFU);
    uint16_t i2 = (uint16_t)((virtual_address >> 21) & 0x1FFU);
    uint16_t i1 = (uint16_t)((virtual_address >> 12) & 0x1FFU);

    uint64_t *pdpt = get_child(space->root, i4, true);
    if (pdpt == NULL) return false;
    uint64_t *pd = get_child(pdpt, i3, true);
    if (pd == NULL) return false;
    uint64_t *pt = get_child(pd, i2, true);
    if (pt == NULL || (pt[i1] & ENTRY_PRESENT) != 0) return false;

    uint64_t leaf_flags = (flags & ~ENTRY_ADDRESS) |
                          ENTRY_PRESENT | ENTRY_USER;
    pt[i1] = (physical_address & ENTRY_ADDRESS) | leaf_flags;
    return true;
}


bool asteroid_address_space_map_allocated_page(asteroid_address_space_t *space,
                                               uint64_t virtual_address,
                                               void *hhdm_page,
                                               uint64_t flags) {
    uintptr_t page = (uintptr_t)hhdm_page;
    if (hhdm_page == NULL || page < hhdm_offset) return false;
    uint64_t physical = (uint64_t)(page - hhdm_offset);
    return asteroid_address_space_map_page(space, virtual_address, physical, flags);
}

static uint64_t *find_leaf(const asteroid_address_space_t *space,
                           uint64_t virtual_address) {
    if (space == NULL || !space->initialized ||
        !valid_user_page(virtual_address)) return NULL;
    uint16_t i4 = (uint16_t)((virtual_address >> 39) & 0x1FFU);
    uint16_t i3 = (uint16_t)((virtual_address >> 30) & 0x1FFU);
    uint16_t i2 = (uint16_t)((virtual_address >> 21) & 0x1FFU);
    uint16_t i1 = (uint16_t)((virtual_address >> 12) & 0x1FFU);
    uint64_t e4 = space->root[i4];
    if ((e4 & (ENTRY_PRESENT | ENTRY_USER)) !=
        (ENTRY_PRESENT | ENTRY_USER)) return NULL;
    uint64_t *pdpt = physical_to_table(e4 & ENTRY_ADDRESS);
    if (pdpt == NULL) return NULL;
    uint64_t e3 = pdpt[i3];
    if ((e3 & (ENTRY_PRESENT | ENTRY_USER)) !=
        (ENTRY_PRESENT | ENTRY_USER)) return NULL;
    uint64_t *pd = physical_to_table(e3 & ENTRY_ADDRESS);
    if (pd == NULL) return NULL;
    uint64_t e2 = pd[i2];
    if ((e2 & (ENTRY_PRESENT | ENTRY_USER)) !=
        (ENTRY_PRESENT | ENTRY_USER)) return NULL;
    uint64_t *pt = physical_to_table(e2 & ENTRY_ADDRESS);
    if (pt == NULL) return NULL;
    return &pt[i1];
}

uint64_t asteroid_address_space_translate(const asteroid_address_space_t *space,
                                          uint64_t virtual_address) {
    uint64_t *leaf = find_leaf(space, virtual_address);
    if (leaf == NULL || (*leaf & ENTRY_PRESENT) == 0) return 0;
    return (*leaf & ENTRY_ADDRESS) | (virtual_address & PAGE_MASK);
}

bool asteroid_address_space_write(const asteroid_address_space_t *space,
                                  uint64_t virtual_address,
                                  const void *source, size_t length) {
    if (space == NULL || source == NULL || !space->initialized ||
        virtual_address >= USER_TOP || length > USER_TOP - virtual_address)
        return false;
    const uint8_t *input = (const uint8_t *)source;
    size_t copied = 0;
    while (copied < length) {
        uint64_t current = virtual_address + copied;
        uint64_t page_va = current & ~PAGE_MASK;
        uint64_t *leaf = find_leaf(space, page_va);
        if (leaf == NULL ||
            (*leaf & (ENTRY_PRESENT | ENTRY_USER)) !=
            (ENTRY_PRESENT | ENTRY_USER))
            return false;
        uint64_t physical = asteroid_address_space_translate(space, page_va);
        if (physical == 0) return false;
        size_t offset = (size_t)(current & PAGE_MASK);
        size_t chunk = ASTEROID_PAGE_SIZE - offset;
        if (chunk > length - copied) chunk = length - copied;
        uint8_t *output = (uint8_t *)(uintptr_t)(physical + hhdm_offset);
        for (size_t i = 0; i < chunk; i++) output[offset + i] = input[copied + i];
        copied += chunk;
    }
    return true;
}

bool asteroid_address_space_is_user_writable(
    const asteroid_address_space_t *space, uint64_t virtual_address,
    size_t length) {
    if (space == NULL || !space->initialized ||
        virtual_address >= USER_TOP || length > USER_TOP - virtual_address)
        return false;
    if (length == 0) return true;

    uint64_t first_page = virtual_address & ~PAGE_MASK;
    uint64_t last_page =
        (virtual_address + (uint64_t)length - 1U) & ~PAGE_MASK;
    for (uint64_t page = first_page;; page += ASTEROID_PAGE_SIZE) {
        uint64_t *leaf = find_leaf(space, page);
        if (leaf == NULL ||
            (*leaf & (ENTRY_PRESENT | ENTRY_USER | ENTRY_WRITABLE)) !=
            (ENTRY_PRESENT | ENTRY_USER | ENTRY_WRITABLE))
            return false;
        if (page == last_page) break;
        if (page > UINT64_MAX - ASTEROID_PAGE_SIZE) return false;
    }
    return true;
}

bool asteroid_address_space_write_user(const asteroid_address_space_t *space,
                                       uint64_t virtual_address,
                                       const void *source, size_t length) {
    if (source == NULL ||
        !asteroid_address_space_is_user_writable(space, virtual_address, length))
        return false;
    if (length == 0) return true;
    return asteroid_address_space_write(space, virtual_address, source, length);
}

bool asteroid_address_space_read(const asteroid_address_space_t *space,
                                 void *destination, uint64_t virtual_address,
                                 size_t length) {
    if (space == NULL || destination == NULL || !space->initialized ||
        virtual_address >= USER_TOP || length > USER_TOP - virtual_address)
        return false;
    uint8_t *output = (uint8_t *)destination;
    size_t copied = 0;
    while (copied < length) {
        uint64_t current = virtual_address + copied;
        uint64_t page_va = current & ~PAGE_MASK;
        uint64_t *leaf = find_leaf(space, page_va);
        if (leaf == NULL ||
            (*leaf & (ENTRY_PRESENT | ENTRY_USER)) !=
            (ENTRY_PRESENT | ENTRY_USER))
            return false;
        uint64_t physical = asteroid_address_space_translate(space, page_va);
        if (physical == 0) return false;
        size_t offset = (size_t)(current & PAGE_MASK);
        size_t chunk = ASTEROID_PAGE_SIZE - offset;
        if (chunk > length - copied) chunk = length - copied;
        const uint8_t *input = (const uint8_t *)(uintptr_t)(physical + hhdm_offset);
        for (size_t i = 0; i < chunk; i++) output[copied + i] = input[offset + i];
        copied += chunk;
    }
    return true;
}

bool asteroid_address_space_test_user_read_protection(void) {
    asteroid_address_space_t test_space = {0};
    if (!asteroid_address_space_create(&test_space)) return false;

    void *page = asteroid_pmm_alloc_page();
    if (page == NULL) {
        (void)asteroid_address_space_destroy(&test_space, true);
        return false;
    }
    ((uint8_t *)page)[0] = 0x5AU;
    const uint64_t test_address = 0x00400000ULL;
    if (!asteroid_address_space_map_allocated_page(
            &test_space, test_address, page,
            ASTEROID_VMM_USER | ASTEROID_VMM_WRITABLE)) {
        (void)asteroid_pmm_free_page(page);
        (void)asteroid_address_space_destroy(&test_space, true);
        return false;
    }

    uint8_t copied = 0U;
    bool user_read_ok =
        asteroid_address_space_read(&test_space, &copied, test_address, 1U) &&
        copied == 0x5AU;
    uint64_t *leaf = find_leaf(&test_space, test_address);
    bool supervisor_read_denied = false;
    bool supervisor_write_denied = false;
    if (leaf != NULL) {
        uint64_t saved_entry = *leaf;
        *leaf &= ~ENTRY_USER;
        supervisor_read_denied =
            !asteroid_address_space_read(&test_space, &copied, test_address, 1U);
        supervisor_write_denied =
            !asteroid_address_space_is_user_writable(
                &test_space, test_address, 1U);
        *leaf = saved_entry;
    }

    bool destroyed = asteroid_address_space_destroy(&test_space, true);
    return user_read_ok && supervisor_read_denied &&
           supervisor_write_denied && destroyed;
}

bool asteroid_address_space_is_user_accessible(
    const asteroid_address_space_t *space, uint64_t virtual_address) {
    uint64_t *leaf = find_leaf(space, virtual_address);
    return leaf != NULL &&
           (*leaf & (ENTRY_PRESENT | ENTRY_USER)) ==
           (ENTRY_PRESENT | ENTRY_USER);
}

bool asteroid_address_space_unmap_page(asteroid_address_space_t *space,
                                       uint64_t virtual_address,
                                       bool free_physical_page) {
    if (space == NULL || !space->initialized ||
        !valid_user_page(virtual_address)) return false;
    uint64_t *leaf = find_leaf(space, virtual_address);
    if (leaf == NULL || (*leaf & ENTRY_PRESENT) == 0) return false;
    uint64_t physical = *leaf & ENTRY_ADDRESS;
    *leaf = 0;
    if (read_cr3() == space->root_physical) {
        __asm__ volatile ("invlpg (%0)" : : "r"(virtual_address) : "memory");
    }
    if (free_physical_page) {
        void *page = (void *)(uintptr_t)(physical + hhdm_offset);
        return asteroid_pmm_free_page(page);
    }
    return true;
}

uint64_t asteroid_address_space_root_physical(const asteroid_address_space_t *space) {
    if (space == NULL || !space->initialized) return 0;
    return space->root_physical;
}

bool asteroid_address_space_switch(asteroid_address_space_t *space) {
    if (!initialized || space == NULL || !space->initialized ||
        space->root_physical == 0) return false;
    write_cr3(space->root_physical);
    return read_cr3() == space->root_physical;
}

bool asteroid_address_space_switch_kernel(void) {
    if (!initialized || kernel_root_physical == 0) return false;
    write_cr3(kernel_root_physical);
    return read_cr3() == kernel_root_physical;
}

static bool release_table(uint64_t *table, uint32_t level,
                          bool free_user_pages) {
    for (uint32_t i = 0; i < 512U; i++) {
        uint64_t entry = table[i];
        if ((entry & ENTRY_PRESENT) == 0) continue;
        uint64_t physical = entry & ENTRY_ADDRESS;
        if (level == 1U) {
            if (free_user_pages) {
                void *page = (void *)(uintptr_t)(physical + hhdm_offset);
                if (!asteroid_pmm_free_page(page)) return false;
            }
        } else {
            uint64_t *child = physical_to_table(physical);
            if (child == NULL ||
                !release_table(child, level - 1U, free_user_pages))
                return false;
            if (!asteroid_pmm_free_page(child)) return false;
        }
        table[i] = 0;
    }
    return true;
}

bool asteroid_address_space_destroy(asteroid_address_space_t *space,
                                    bool free_user_pages) {
    if (!initialized || space == NULL || !space->initialized ||
        read_cr3() == space->root_physical) return false;

    for (uint32_t i = 0; i < KERNEL_PML4_FIRST; i++) {
        uint64_t entry = space->root[i];
        if ((entry & ENTRY_PRESENT) == 0) continue;
        uint64_t *pdpt = physical_to_table(entry & ENTRY_ADDRESS);
        if (pdpt == NULL || !release_table(pdpt, 3U, free_user_pages))
            return false;
        if (!asteroid_pmm_free_page(pdpt)) return false;
        space->root[i] = 0;
    }
    if (!asteroid_pmm_free_page(space->root)) return false;
    space->root = NULL;
    space->root_physical = 0;
    space->initialized = false;
    return true;
}
