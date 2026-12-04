#ifndef ASTEROID_PCI_H
#define ASTEROID_PCI_H

#include <stdbool.h>
#include <stdint.h>

#define ASTEROID_PCI_MAX_DEVICES 64U
#define ASTEROID_PCI_BAR_COUNT 6U

typedef struct {
    uint8_t bus;
    uint8_t device;
    uint8_t function;
    uint8_t header_type;
    uint8_t class_code;
    uint8_t subclass;
    uint8_t programming_interface;
    uint8_t revision;
    uint8_t interrupt_line;
    uint8_t interrupt_pin;
    uint16_t vendor_id;
    uint16_t device_id;
    uint16_t command;
    uint32_t bars[ASTEROID_PCI_BAR_COUNT];
} asteroid_pci_device_t;

typedef struct {
    bool is_io;
    bool is_64_bit;
    bool prefetchable;
    uint64_t base;
    uint64_t size;
} asteroid_pci_bar_t;

bool asteroid_pci_init(void);
bool asteroid_pci_scan(void);
uint32_t asteroid_pci_device_count(void);
bool asteroid_pci_get_device(uint32_t index, asteroid_pci_device_t *device);
bool asteroid_pci_find_device(uint16_t vendor_id, uint16_t device_id,
                              uint32_t start_index,
                              asteroid_pci_device_t *device);
bool asteroid_pci_config_address(uint8_t bus, uint8_t device, uint8_t function,
                                 uint8_t offset, uint32_t *address);
bool asteroid_pci_config_read32(uint8_t bus, uint8_t device, uint8_t function,
                                uint8_t offset, uint32_t *value);
bool asteroid_pci_config_write32(uint8_t bus, uint8_t device, uint8_t function,
                                 uint8_t offset, uint32_t value);
bool asteroid_pci_config_write16(uint8_t bus, uint8_t device, uint8_t function,
                                 uint8_t offset, uint16_t value);
bool asteroid_pci_decode_bar(uint32_t raw_low, uint32_t raw_high,
                             uint32_t mask_low, uint32_t mask_high,
                             bool high_valid, asteroid_pci_bar_t *bar);
bool asteroid_pci_probe_bar(const asteroid_pci_device_t *device,
                            uint32_t bar_index, asteroid_pci_bar_t *bar);

#ifdef ASTEROID_PCI_TESTING
void asteroid_pci_test_reset(void);
bool asteroid_pci_test_set_config(uint8_t bus, uint8_t device,
                                  uint8_t function, uint8_t offset,
                                  uint32_t value);
bool asteroid_pci_test_set_bar_mask(uint8_t bus, uint8_t device,
                                    uint8_t function, uint32_t bar_index,
                                    uint32_t mask);
#endif

#endif
