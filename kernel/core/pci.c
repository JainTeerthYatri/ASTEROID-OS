#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <asteroid/pci.h>

#define PCI_CONFIG_ADDRESS 0xCF8U
#define PCI_CONFIG_DATA 0xCFCU
#define PCI_COMMAND_IO 0x0001U
#define PCI_COMMAND_MEMORY 0x0002U
#define PCI_COMMAND_BUS_MASTER 0x0004U

static bool pci_initialized;
static asteroid_pci_device_t pci_devices[ASTEROID_PCI_MAX_DEVICES];
static uint32_t pci_devices_used;

#ifdef ASTEROID_PCI_TESTING
static uint32_t test_config[3][32][8][64];
static uint32_t test_bar_masks[3][32][8][ASTEROID_PCI_BAR_COUNT];
static bool test_bar_probe[3][32][8][ASTEROID_PCI_BAR_COUNT];
#endif

#ifndef ASTEROID_PCI_TESTING
static inline void outw(uint16_t port, uint16_t value) {
    __asm__ volatile ("outw %0, %1" : : "a"(value), "Nd"(port));
}
static inline void outl(uint16_t port, uint32_t value) {
    __asm__ volatile ("outl %0, %1" : : "a"(value), "Nd"(port));
}
static inline uint32_t inl(uint16_t port) {
    uint32_t value;
    __asm__ volatile ("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
#endif

bool asteroid_pci_config_address(uint8_t bus, uint8_t device,
                                 uint8_t function, uint8_t offset,
                                 uint32_t *address) {
    if (address == NULL || device > 31U || function > 7U ||
        offset > 0xFCU || (offset & 3U) != 0U) return false;
    *address = 0x80000000U | ((uint32_t)bus << 16) |
               ((uint32_t)device << 11) | ((uint32_t)function << 8) |
               (uint32_t)offset;
    return true;
}

bool asteroid_pci_config_read32(uint8_t bus, uint8_t device,
                                uint8_t function, uint8_t offset,
                                uint32_t *value) {
    uint32_t address;
    if (value == NULL ||
        !asteroid_pci_config_address(bus, device, function, offset, &address))
        return false;
#ifdef ASTEROID_PCI_TESTING
    if (bus >= 3U) {
        *value = 0xFFFFFFFFU;
        return true;
    }
    if (offset >= 0x10U && offset <= 0x24U) {
        uint32_t bar = (offset - 0x10U) / 4U;
        if (test_bar_probe[bus][device][function][bar]) {
            *value = test_bar_masks[bus][device][function][bar];
            return true;
        }
    }
    *value = test_config[bus][device][function][offset / 4U];
#else
    outl(PCI_CONFIG_ADDRESS, address);
    *value = inl(PCI_CONFIG_DATA);
#endif
    return true;
}

bool asteroid_pci_config_write32(uint8_t bus, uint8_t device,
                                 uint8_t function, uint8_t offset,
                                 uint32_t value) {
    uint32_t address;
    if (!asteroid_pci_config_address(bus, device, function, offset, &address))
        return false;
#ifdef ASTEROID_PCI_TESTING
    if (bus >= 3U) return false;
    if (offset >= 0x10U && offset <= 0x24U) {
        uint32_t bar = (offset - 0x10U) / 4U;
        test_bar_probe[bus][device][function][bar] = (value == 0xFFFFFFFFU);
        if (value == 0xFFFFFFFFU) return true;
    }
    test_config[bus][device][function][offset / 4U] = value;
#else
    outl(PCI_CONFIG_ADDRESS, address);
    outl(PCI_CONFIG_DATA, value);
#endif
    return true;
}

bool asteroid_pci_config_write16(uint8_t bus, uint8_t device,
                                 uint8_t function, uint8_t offset,
                                 uint16_t value) {
    uint32_t address;
    if ((offset & 1U) != 0U || offset > 0xFEU) return false;
    if (!asteroid_pci_config_address(bus, device, function,
                                     (uint8_t)(offset & 0xFCU), &address))
        return false;
#ifdef ASTEROID_PCI_TESTING
    if (bus >= 3U) return false;
    uint32_t *dword = &test_config[bus][device][function][offset / 4U];
    if ((offset & 2U) == 0U)
        *dword = (*dword & 0xFFFF0000U) | value;
    else
        *dword = (*dword & 0x0000FFFFU) | ((uint32_t)value << 16);
#else
    outl(PCI_CONFIG_ADDRESS, address);
    outw((uint16_t)(PCI_CONFIG_DATA + (offset & 2U)), value);
#endif
    return true;
}

bool asteroid_pci_init(void) {
    if (pci_initialized) return false;
    pci_devices_used = 0U;
    pci_initialized = true;
    return true;
}

static bool enqueue_bus(uint8_t bus, uint8_t queue[256],
                        uint16_t *tail, bool visited[256]) {
    if (visited[bus]) return true;
    if (*tail >= 256U) return false;
    visited[bus] = true;
    queue[*tail] = bus;
    ++(*tail);
    return true;
}

bool asteroid_pci_scan(void) {
    if (!pci_initialized) return false;
    pci_devices_used = 0U;
    uint8_t bus_queue[256];
    bool bus_visited[256] = { false };
    uint16_t head = 0U, tail = 0U;
    if (!enqueue_bus(0U, bus_queue, &tail, bus_visited)) return false;

    while (head < tail) {
        uint8_t bus = bus_queue[head++];
        for (uint8_t device = 0U; device < 32U; ++device) {
            uint32_t id0, header0;
            if (!asteroid_pci_config_read32(bus, device, 0U, 0x00U, &id0) ||
                (uint16_t)id0 == 0xFFFFU) continue;
            if (!asteroid_pci_config_read32(bus, device, 0U, 0x0CU, &header0))
                return false;
            uint8_t function_count =
                (((header0 >> 23) & 1U) != 0U) ? 8U : 1U;

            for (uint8_t function = 0U; function < function_count; ++function) {
                uint32_t id = id0, header = header0;
                if (function != 0U) {
                    if (!asteroid_pci_config_read32(bus, device, function,
                                                    0x00U, &id) ||
                        (uint16_t)id == 0xFFFFU) continue;
                    if (!asteroid_pci_config_read32(bus, device, function,
                                                    0x0CU, &header)) return false;
                }

                uint32_t class_revision, command_status, interrupt;
                if (!asteroid_pci_config_read32(bus, device, function, 0x08U,
                                                &class_revision) ||
                    !asteroid_pci_config_read32(bus, device, function, 0x04U,
                                                &command_status) ||
                    !asteroid_pci_config_read32(bus, device, function, 0x3CU,
                                                &interrupt)) return false;
                if (pci_devices_used >= ASTEROID_PCI_MAX_DEVICES) return false;

                asteroid_pci_device_t *entry = &pci_devices[pci_devices_used++];
                entry->bus = bus;
                entry->device = device;
                entry->function = function;
                entry->header_type = (uint8_t)(header >> 16);
                entry->class_code = (uint8_t)(class_revision >> 24);
                entry->subclass = (uint8_t)(class_revision >> 16);
                entry->programming_interface = (uint8_t)(class_revision >> 8);
                entry->revision = (uint8_t)class_revision;
                entry->vendor_id = (uint16_t)id;
                entry->device_id = (uint16_t)(id >> 16);
                entry->command = (uint16_t)command_status;
                entry->interrupt_line = (uint8_t)interrupt;
                entry->interrupt_pin = (uint8_t)(interrupt >> 8);

                uint8_t header_kind = entry->header_type & 0x7FU;
                uint32_t bar_count = header_kind == 0U ? 6U :
                                     header_kind == 1U ? 2U :
                                     header_kind == 2U ? 1U : 0U;
                for (uint32_t bar = 0; bar < ASTEROID_PCI_BAR_COUNT; ++bar) {
                    entry->bars[bar] = 0U;
                    if (bar < bar_count) {
                        uint32_t value;
                        if (!asteroid_pci_config_read32(
                                bus, device, function,
                                (uint8_t)(0x10U + bar * 4U), &value))
                            return false;
                        entry->bars[bar] = value;
                    }
                }

                if (entry->class_code == 0x06U &&
                    entry->subclass == 0x04U && header_kind == 1U) {
                    uint32_t buses;
                    if (!asteroid_pci_config_read32(bus, device, function,
                                                    0x18U, &buses)) return false;
                    uint8_t secondary = (uint8_t)(buses >> 8);
                    uint8_t subordinate = (uint8_t)(buses >> 16);
                    if (secondary != 0U && secondary <= subordinate) {
                        for (uint16_t child_bus = secondary;
                             child_bus <= subordinate; ++child_bus) {
                            if (!enqueue_bus((uint8_t)child_bus, bus_queue,
                                             &tail, bus_visited)) return false;
                        }
                    }
                }
            }
        }
    }
    return true;
}

uint32_t asteroid_pci_device_count(void) {
    return pci_initialized ? pci_devices_used : 0U;
}

bool asteroid_pci_get_device(uint32_t index, asteroid_pci_device_t *device) {
    if (!pci_initialized || device == NULL || index >= pci_devices_used)
        return false;
    *device = pci_devices[index];
    return true;
}

bool asteroid_pci_find_device(uint16_t vendor_id, uint16_t device_id,
                              uint32_t start_index,
                              asteroid_pci_device_t *device) {
    if (!pci_initialized || device == NULL || start_index > pci_devices_used)
        return false;
    for (uint32_t i = start_index; i < pci_devices_used; ++i) {
        if (pci_devices[i].vendor_id == vendor_id &&
            pci_devices[i].device_id == device_id) {
            *device = pci_devices[i];
            return true;
        }
    }
    return false;
}

bool asteroid_pci_decode_bar(uint32_t raw_low, uint32_t raw_high,
                             uint32_t mask_low, uint32_t mask_high,
                             bool high_valid, asteroid_pci_bar_t *bar) {
    if (bar == NULL || raw_low == 0U || raw_low == 0xFFFFFFFFU) return false;
    uint64_t base, size;
    bool is_io = (raw_low & 1U) != 0U;
    bool is_64 = false;
    bool prefetchable = false;

    if (is_io) {
        uint32_t mask = mask_low & 0xFFFFFFFCU;
        uint32_t size32 = (uint32_t)(~mask + 1U);
        base = raw_low & 0xFFFFFFFCU;
        size = size32;
    } else {
        uint32_t type = (raw_low >> 1) & 3U;
        if (type == 2U) {
            if (!high_valid) return false;
            is_64 = true;
            base = ((uint64_t)raw_high << 32) |
                   (uint64_t)(raw_low & 0xFFFFFFF0U);
            uint64_t mask = ((uint64_t)mask_high << 32) |
                            (uint64_t)(mask_low & 0xFFFFFFF0U);
            size = ~mask + 1U;
        } else if (type == 0U) {
            if (high_valid) return false;
            uint32_t mask = mask_low & 0xFFFFFFF0U;
            uint32_t size32 = (uint32_t)(~mask + 1U);
            base = raw_low & 0xFFFFFFF0U;
            size = size32;
        } else {
            return false;
        }
        prefetchable = (raw_low & 0x08U) != 0U;
    }

    if (size == 0U || base == 0U || (size & (size - 1U)) != 0U ||
        (base & (size - 1U)) != 0U || base > UINT64_MAX - size)
        return false;
    bar->is_io = is_io;
    bar->is_64_bit = is_64;
    bar->prefetchable = prefetchable;
    bar->base = base;
    bar->size = size;
    return true;
}

bool asteroid_pci_probe_bar(const asteroid_pci_device_t *device,
                            uint32_t bar_index, asteroid_pci_bar_t *bar) {
    if (!pci_initialized || device == NULL || bar == NULL ||
        bar_index >= ASTEROID_PCI_BAR_COUNT) return false;
    uint8_t header_kind = device->header_type & 0x7FU;
    uint32_t bar_count = header_kind == 0U ? 6U :
                         header_kind == 1U ? 2U :
                         header_kind == 2U ? 1U : 0U;
    if (bar_index >= bar_count) return false;

    uint32_t identity;
    if (!asteroid_pci_config_read32(device->bus, device->device,
                                    device->function, 0x00U, &identity) ||
        (uint16_t)identity != device->vendor_id ||
        (uint16_t)(identity >> 16) != device->device_id) return false;

    uint8_t offset = (uint8_t)(0x10U + bar_index * 4U);
    uint32_t raw_low, raw_high = 0U, mask_low, mask_high = 0U, command_status;
    if (!asteroid_pci_config_read32(device->bus, device->device,
                                    device->function, offset, &raw_low) ||
        !asteroid_pci_config_read32(device->bus, device->device,
                                    device->function, 0x04U, &command_status))
        return false;
    bool is_64 = (raw_low & 1U) == 0U && (((raw_low >> 1) & 3U) == 2U);
    if (is_64) {
        if (bar_index + 1U >= bar_count ||
            !asteroid_pci_config_read32(device->bus, device->device,
                                        device->function,
                                        (uint8_t)(offset + 4U), &raw_high))
            return false;
    }

    uint16_t command = (uint16_t)command_status;
    if (!asteroid_pci_config_write16(device->bus, device->device,
                                     device->function, 0x04U,
                                     (uint16_t)(command &
                                     ~(PCI_COMMAND_IO | PCI_COMMAND_MEMORY |
                                       PCI_COMMAND_BUS_MASTER)))) return false;

    bool probe_ok = asteroid_pci_config_write32(device->bus, device->device,
                                                 device->function, offset,
                                                 0xFFFFFFFFU);
    if (probe_ok && is_64)
        probe_ok = asteroid_pci_config_write32(
            device->bus, device->device, device->function,
            (uint8_t)(offset + 4U), 0xFFFFFFFFU);
    if (probe_ok)
        probe_ok = asteroid_pci_config_read32(device->bus, device->device,
                                              device->function, offset,
                                              &mask_low);
    if (probe_ok && is_64)
        probe_ok = asteroid_pci_config_read32(
            device->bus, device->device, device->function,
            (uint8_t)(offset + 4U), &mask_high);

    bool restore_ok = asteroid_pci_config_write32(device->bus, device->device,
                                                   device->function, offset,
                                                   raw_low);
    if (is_64)
        restore_ok = asteroid_pci_config_write32(
            device->bus, device->device, device->function,
            (uint8_t)(offset + 4U), raw_high) && restore_ok;
    restore_ok = asteroid_pci_config_write16(device->bus, device->device,
                                              device->function, 0x04U,
                                              (uint16_t)(command &
                                              (uint16_t)~PCI_COMMAND_BUS_MASTER)) &&
                restore_ok;
    if (!probe_ok || !restore_ok) return false;
    return asteroid_pci_decode_bar(raw_low, raw_high, mask_low, mask_high,
                                   is_64, bar);
}

#ifdef ASTEROID_PCI_TESTING
void asteroid_pci_test_reset(void) {
    pci_initialized = false;
    pci_devices_used = 0U;
    for (uint32_t b = 0; b < 3U; ++b)
        for (uint32_t d = 0; d < 32U; ++d)
            for (uint32_t f = 0; f < 8U; ++f) {
                for (uint32_t r = 0; r < 64U; ++r)
                    test_config[b][d][f][r] = 0xFFFFFFFFU;
                for (uint32_t bar = 0; bar < ASTEROID_PCI_BAR_COUNT; ++bar) {
                    test_bar_masks[b][d][f][bar] = 0xFFFFFFFFU;
                    test_bar_probe[b][d][f][bar] = false;
                }
            }
}

bool asteroid_pci_test_set_config(uint8_t bus, uint8_t device,
                                  uint8_t function, uint8_t offset,
                                  uint32_t value) {
    uint32_t address;
    if (bus >= 3U ||
        !asteroid_pci_config_address(bus, device, function, offset, &address))
        return false;
    test_config[bus][device][function][offset / 4U] = value;
    return true;
}

bool asteroid_pci_test_set_bar_mask(uint8_t bus, uint8_t device,
                                    uint8_t function, uint32_t bar_index,
                                    uint32_t mask) {
    if (bus >= 3U || device > 31U || function > 7U ||
        bar_index >= ASTEROID_PCI_BAR_COUNT) return false;
    test_bar_masks[bus][device][function][bar_index] = mask;
    return true;
}
#endif
