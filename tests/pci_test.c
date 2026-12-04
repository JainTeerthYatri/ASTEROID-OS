#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/pci.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "PCI test failed at line %d: %s\n", __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void) {
    uint32_t address = 0U;
    CHECK(asteroid_pci_config_address(1U, 2U, 3U, 0x40U, &address));
    CHECK(address == 0x80011340U);
    CHECK(!asteroid_pci_config_address(0U, 32U, 0U, 0U, &address));
    CHECK(!asteroid_pci_config_address(0U, 0U, 8U, 0U, &address));
    CHECK(!asteroid_pci_config_address(0U, 0U, 0U, 0xFEU, &address));
    CHECK(!asteroid_pci_config_address(0U, 0U, 0U, 0U, NULL));

    asteroid_pci_bar_t bar;
    CHECK(asteroid_pci_decode_bar(0xFEBE0000U, 0U, 0xFFFE0000U,
                                  0U, false, &bar));
    CHECK(!bar.is_io && !bar.is_64_bit && !bar.prefetchable);
    CHECK(bar.base == 0xFEBE0000ULL && bar.size == 0x20000ULL);

    CHECK(asteroid_pci_decode_bar(0x0000C001U, 0U, 0xFFFFFFE1U,
                                  0U, false, &bar));
    CHECK(bar.is_io && bar.base == 0xC000ULL && bar.size == 0x20ULL);

    CHECK(asteroid_pci_decode_bar(0x0000000CU, 0x00000001U,
                                  0xFFFFE00CU, 0xFFFFFFFFU, true, &bar));
    CHECK(!bar.is_io && bar.is_64_bit && bar.prefetchable);
    CHECK(bar.base == 0x100000000ULL && bar.size == 0x2000ULL);

    CHECK(!asteroid_pci_decode_bar(0x00000002U, 0U, 0xFFFFFFF0U,
                                   0U, false, &bar));
    CHECK(!asteroid_pci_decode_bar(0x00000010U, 0U, 0U,
                                   0U, false, &bar));
    CHECK(!asteroid_pci_decode_bar(0U, 0U, 0U, 0U, false, &bar));
    CHECK(!asteroid_pci_decode_bar(0xFEBE0000U, 0U, 0xFFFE0000U,
                                   0U, false, NULL));

    asteroid_pci_test_reset();
    CHECK(asteroid_pci_test_set_config(0U, 0U, 0U, 0x00U, 0x12378086U));
    CHECK(asteroid_pci_test_set_config(0U, 0U, 0U, 0x04U, 0U));
    CHECK(asteroid_pci_test_set_config(0U, 0U, 0U, 0x08U, 0x06000002U));
    CHECK(asteroid_pci_test_set_config(0U, 0U, 0U, 0x0CU, 0U));

    CHECK(asteroid_pci_test_set_config(0U, 1U, 0U, 0x00U, 0x24488086U));
    CHECK(asteroid_pci_test_set_config(0U, 1U, 0U, 0x08U, 0x06040001U));
    CHECK(asteroid_pci_test_set_config(0U, 1U, 0U, 0x0CU, 0x00010000U));
    CHECK(asteroid_pci_test_set_config(0U, 1U, 0U, 0x18U, 0x00020100U));

    CHECK(asteroid_pci_test_set_config(1U, 0U, 0U, 0x00U, 0x100E8086U));
    CHECK(asteroid_pci_test_set_config(1U, 0U, 0U, 0x08U, 0x02000001U));
    CHECK(asteroid_pci_test_set_config(1U, 0U, 0U, 0x0CU, 0U));
    CHECK(asteroid_pci_test_set_config(1U, 0U, 0U, 0x10U, 0xFEBE0000U));
    CHECK(asteroid_pci_test_set_bar_mask(1U, 0U, 0U, 0U, 0xFFFF8000U));
    CHECK(asteroid_pci_test_set_config(1U, 0U, 0U, 0x3CU, 0x0000010BU));

    CHECK(asteroid_pci_test_set_config(0U, 2U, 0U, 0x00U, 0x11111234U));
    CHECK(asteroid_pci_test_set_config(0U, 2U, 0U, 0x08U, 0x02000001U));
    CHECK(asteroid_pci_test_set_config(0U, 2U, 0U, 0x0CU, 0x00800000U));
    CHECK(asteroid_pci_test_set_config(0U, 2U, 1U, 0x00U, 0x813910ECU));
    CHECK(asteroid_pci_test_set_config(0U, 2U, 1U, 0x08U, 0x02000001U));
    CHECK(asteroid_pci_test_set_config(0U, 2U, 1U, 0x0CU, 0U));

    CHECK(asteroid_pci_test_set_config(2U, 0U, 0U, 0x00U, 0x100F8086U));
    CHECK(asteroid_pci_test_set_config(2U, 0U, 0U, 0x08U, 0x02000001U));
    CHECK(asteroid_pci_test_set_config(2U, 0U, 0U, 0x0CU, 0U));

    CHECK(asteroid_pci_init());
    CHECK(!asteroid_pci_init());
    CHECK(asteroid_pci_scan());
    CHECK(asteroid_pci_device_count() == 6U);

    asteroid_pci_device_t device;
    CHECK(asteroid_pci_get_device(0U, &device));
    CHECK(device.vendor_id == 0x8086U && device.device_id == 0x1237U);
    CHECK(device.class_code == 0x06U && device.subclass == 0x00U);

    CHECK(asteroid_pci_find_device(0x8086U, 0x100EU, 0U, &device));
    CHECK(device.bus == 1U && device.device == 0U && device.function == 0U);
    CHECK(device.class_code == 0x02U && device.subclass == 0x00U);
    CHECK(device.interrupt_line == 0x0BU && device.interrupt_pin == 1U);
    CHECK(device.bars[0] == 0xFEBE0000U);
    CHECK(asteroid_pci_probe_bar(&device, 0U, &bar));
    CHECK(!bar.is_io && bar.base == 0xFEBE0000ULL && bar.size == 0x8000ULL);
    uint32_t command_after_probe = 0U;
    CHECK(asteroid_pci_config_read32(1U, 0U, 0U, 0x04U,
                                     &command_after_probe));
    CHECK((command_after_probe & 0x0007U) == 0x0003U);

    CHECK(asteroid_pci_find_device(0x10ECU, 0x8139U, 0U, &device));
    CHECK(device.bus == 0U && device.device == 2U && device.function == 1U);
    CHECK(asteroid_pci_find_device(0x8086U, 0x100FU, 0U, &device));
    CHECK(device.bus == 2U && device.device == 0U && device.function == 0U);
    CHECK(!asteroid_pci_find_device(0xFFFFU, 0xFFFFU, 0U, &device));
    CHECK(!asteroid_pci_get_device(ASTEROID_PCI_MAX_DEVICES, &device));
    CHECK(!asteroid_pci_get_device(0U, NULL));

    puts("PCI_DISCOVERY_TESTS_OK");
    return 0;
}
