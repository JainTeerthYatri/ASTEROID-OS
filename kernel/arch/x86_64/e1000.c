#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <asteroid/e1000.h>
#include <asteroid/pmm.h>
#include <asteroid/vmm.h>

#define E1000_VENDOR_ID 0x8086U
#define E1000_DEVICE_ID 0x100EU
#define E1000_MMIO_VIRTUAL_BASE 0xFFFFC00000000000ULL
#define E1000_MMIO_MAX_SIZE 0x00100000ULL
#define E1000_RING_COUNT 8U
#define E1000_RX_BUFFER_SIZE 2048U
#define E1000_TX_BUFFER_SIZE 2048U

#define E1000_REG_CTRL 0x0000U
#define E1000_REG_STATUS 0x0008U
#define E1000_REG_TCTL 0x0400U
#define E1000_REG_TIPG 0x0410U
#define E1000_REG_RCTL 0x0100U
#define E1000_REG_RDBAL 0x2800U
#define E1000_REG_RDBAH 0x2804U
#define E1000_REG_RDLEN 0x2808U
#define E1000_REG_RDH 0x2810U
#define E1000_REG_RDT 0x2818U
#define E1000_REG_TDBAL 0x3800U
#define E1000_REG_TDBAH 0x3804U
#define E1000_REG_TDLEN 0x3808U
#define E1000_REG_TDH 0x3810U
#define E1000_REG_TDT 0x3818U
#define E1000_REG_RAL0 0x5400U
#define E1000_REG_RAH0 0x5404U
#define E1000_REG_IMC 0x00D8U

#define E1000_CTRL_RST (1U << 26)
#define E1000_STATUS_LINK_UP (1U << 1)
#define E1000_RCTL_ENABLE (1U << 1)
#define E1000_RCTL_BROADCAST_ACCEPT (1U << 15)
#define E1000_RCTL_STRIP_CRC (1U << 26)
#define E1000_TCTL_ENABLE (1U << 1)
#define E1000_TCTL_PAD_SHORT_PACKETS (1U << 3)
#define E1000_TXD_CMD_EOP (1U << 0)
#define E1000_TXD_CMD_IFCS (1U << 1)
#define E1000_TXD_CMD_RS (1U << 3)
#define E1000_TXD_STATUS_DD (1U << 0)
#define E1000_RXD_STATUS_DD (1U << 0)

typedef struct __attribute__((packed)) {
    uint64_t buffer_address;
    uint16_t length;
    uint16_t checksum;
    uint8_t status;
    uint8_t errors;
    uint16_t special;
} e1000_rx_descriptor_t;

typedef struct __attribute__((packed)) {
    uint64_t buffer_address;
    uint16_t length;
    uint8_t checksum_offset;
    uint8_t command;
    uint8_t status;
    uint8_t checksum_start;
    uint16_t special;
} e1000_tx_descriptor_t;

typedef char e1000_rx_descriptor_size_check[
    sizeof(e1000_rx_descriptor_t) == 16U ? 1 : -1];
typedef char e1000_tx_descriptor_size_check[
    sizeof(e1000_tx_descriptor_t) == 16U ? 1 : -1];

static asteroid_pci_device_t active_device;
static bool pci_device_valid;
static bool device_initialized;
static uint16_t original_pci_command;
static volatile uint8_t *mmio_base;
static uint64_t mmio_size;
static uint32_t mmio_page_count;
static void *rx_ring_page;
static void *tx_ring_page;
static uint64_t rx_ring_physical;
static uint64_t tx_ring_physical;
static void *rx_buffers[E1000_RING_COUNT];
static void *tx_buffers[E1000_RING_COUNT];
static uint64_t rx_buffer_physical[E1000_RING_COUNT];
static uint64_t tx_buffer_physical[E1000_RING_COUNT];
static volatile e1000_rx_descriptor_t *rx_ring;
static volatile e1000_tx_descriptor_t *tx_ring;
static uint32_t rx_next;
static uint32_t tx_next;
static uint8_t mac_address[6];

static void memory_zero(void *destination, uint32_t length) {
    uint8_t *bytes = (uint8_t *)destination;
    for (uint32_t i = 0; i < length; ++i) bytes[i] = 0U;
}

static void memory_copy(void *destination, const void *source,
                        uint32_t length) {
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    for (uint32_t i = 0; i < length; ++i) out[i] = in[i];
}

static bool register_read(uint32_t offset, uint32_t *value) {
    if (mmio_base == NULL || value == NULL || (offset & 3U) != 0U ||
        (uint64_t)offset + sizeof(uint32_t) > mmio_size) return false;
    volatile uint32_t *reg =
        (volatile uint32_t *)(uintptr_t)(mmio_base + offset);
    *value = *reg;
    return true;
}

static bool register_write(uint32_t offset, uint32_t value) {
    if (mmio_base == NULL || (offset & 3U) != 0U ||
        (uint64_t)offset + sizeof(uint32_t) > mmio_size) return false;
    volatile uint32_t *reg =
        (volatile uint32_t *)(uintptr_t)(mmio_base + offset);
    *reg = value;
    return true;
}

static bool wait_register_clear(uint32_t offset, uint32_t mask) {
    for (uint32_t i = 0; i < 1000000U; ++i) {
        uint32_t value;
        if (!register_read(offset, &value)) return false;
        if ((value & mask) == 0U) return true;
        __asm__ volatile ("pause");
    }
    return false;
}

static bool map_mmio(const asteroid_pci_bar_t *bar) {
    if (bar == NULL || bar->is_io || bar->base == 0U ||
        bar->size < 0x6000U || bar->size > E1000_MMIO_MAX_SIZE ||
        (bar->base & (ASTEROID_PAGE_SIZE - 1U)) != 0U ||
        (bar->size & (ASTEROID_PAGE_SIZE - 1U)) != 0U ||
        bar->base > UINT64_MAX - bar->size) return false;

    uint32_t pages = (uint32_t)(bar->size / ASTEROID_PAGE_SIZE);
    uint32_t mapped = 0U;
    for (; mapped < pages; ++mapped) {
        uint64_t virtual_address = E1000_MMIO_VIRTUAL_BASE +
                                   (uint64_t)mapped * ASTEROID_PAGE_SIZE;
        uint64_t physical_address = bar->base +
                                   (uint64_t)mapped * ASTEROID_PAGE_SIZE;
        if (asteroid_vmm_translate(virtual_address) != 0U ||
            !asteroid_vmm_map_page(virtual_address, physical_address,
                ASTEROID_VMM_WRITABLE | ASTEROID_VMM_WRITE_THROUGH |
                ASTEROID_VMM_CACHE_DISABLE | ASTEROID_VMM_NO_EXECUTE)) {
            for (uint32_t i = 0; i < mapped; ++i)
                (void)asteroid_vmm_unmap_page(
                    E1000_MMIO_VIRTUAL_BASE +
                    (uint64_t)i * ASTEROID_PAGE_SIZE);
            return false;
        }
    }
    mmio_base = (volatile uint8_t *)(uintptr_t)E1000_MMIO_VIRTUAL_BASE;
    mmio_size = bar->size;
    mmio_page_count = pages;
    return true;
}

static bool allocate_dma_page(void **page_out, uint64_t *physical_out) {
    if (page_out == NULL || physical_out == NULL) return false;
    void *page = asteroid_pmm_alloc_page();
    if (page == NULL) return false;
    memory_zero(page, (uint32_t)ASTEROID_PAGE_SIZE);
    if (!asteroid_pmm_virtual_to_physical(page, physical_out) ||
        (*physical_out & (ASTEROID_PAGE_SIZE - 1U)) != 0U) {
        (void)asteroid_pmm_free_page(page);
        return false;
    }
    *page_out = page;
    return true;
}

static bool allocate_dma_resources(void) {
    if (!allocate_dma_page(&rx_ring_page, &rx_ring_physical) ||
        !allocate_dma_page(&tx_ring_page, &tx_ring_physical)) return false;
    rx_ring = (volatile e1000_rx_descriptor_t *)rx_ring_page;
    tx_ring = (volatile e1000_tx_descriptor_t *)tx_ring_page;

    for (uint32_t i = 0; i < E1000_RING_COUNT; ++i) {
        if (!allocate_dma_page(&rx_buffers[i], &rx_buffer_physical[i]) ||
            !allocate_dma_page(&tx_buffers[i], &tx_buffer_physical[i]))
            return false;
        rx_ring[i].buffer_address = rx_buffer_physical[i];
        rx_ring[i].length = 0U;
        rx_ring[i].checksum = 0U;
        rx_ring[i].status = 0U;
        rx_ring[i].errors = 0U;
        rx_ring[i].special = 0U;
        tx_ring[i].buffer_address = tx_buffer_physical[i];
        tx_ring[i].length = 0U;
        tx_ring[i].checksum_offset = 0U;
        tx_ring[i].command = 0U;
        tx_ring[i].status = E1000_TXD_STATUS_DD;
        tx_ring[i].checksum_start = 0U;
        tx_ring[i].special = 0U;
    }
    return true;
}

static void free_dma_resources(void) {
    for (uint32_t i = 0; i < E1000_RING_COUNT; ++i) {
        if (rx_buffers[i] != NULL) {
            (void)asteroid_pmm_free_page(rx_buffers[i]);
            rx_buffers[i] = NULL;
        }
        if (tx_buffers[i] != NULL) {
            (void)asteroid_pmm_free_page(tx_buffers[i]);
            tx_buffers[i] = NULL;
        }
        rx_buffer_physical[i] = 0U;
        tx_buffer_physical[i] = 0U;
    }
    if (rx_ring_page != NULL) {
        (void)asteroid_pmm_free_page(rx_ring_page);
        rx_ring_page = NULL;
    }
    if (tx_ring_page != NULL) {
        (void)asteroid_pmm_free_page(tx_ring_page);
        tx_ring_page = NULL;
    }
    rx_ring = NULL;
    tx_ring = NULL;
    rx_ring_physical = 0U;
    tx_ring_physical = 0U;
}

static void unmap_mmio(void) {
    if (mmio_base != NULL) {
        for (uint32_t i = 0; i < mmio_page_count; ++i)
            (void)asteroid_vmm_unmap_page(
                E1000_MMIO_VIRTUAL_BASE +
                (uint64_t)i * ASTEROID_PAGE_SIZE);
    }
    mmio_base = NULL;
    mmio_size = 0U;
    mmio_page_count = 0U;
}

static bool configure_rings(void) {
    if (rx_ring == NULL || tx_ring == NULL ||
        rx_ring_physical == 0U || tx_ring_physical == 0U) return false;

    if (!register_write(E1000_REG_RDBAL, (uint32_t)rx_ring_physical) ||
        !register_write(E1000_REG_RDBAH, (uint32_t)(rx_ring_physical >> 32)) ||
        !register_write(E1000_REG_RDLEN,
                        E1000_RING_COUNT * sizeof(e1000_rx_descriptor_t)) ||
        !register_write(E1000_REG_RDH, 0U) ||
        !register_write(E1000_REG_RDT, E1000_RING_COUNT - 1U) ||
        !register_write(E1000_REG_TDBAL, (uint32_t)tx_ring_physical) ||
        !register_write(E1000_REG_TDBAH, (uint32_t)(tx_ring_physical >> 32)) ||
        !register_write(E1000_REG_TDLEN,
                        E1000_RING_COUNT * sizeof(e1000_tx_descriptor_t)) ||
        !register_write(E1000_REG_TDH, 0U) ||
        !register_write(E1000_REG_TDT, 0U)) return false;
    rx_next = 0U;
    tx_next = 0U;
    return true;
}

static bool read_mac_address(void) {
    uint32_t low, high;
    if (!register_read(E1000_REG_RAL0, &low) ||
        !register_read(E1000_REG_RAH0, &high)) return false;
    mac_address[0] = (uint8_t)low;
    mac_address[1] = (uint8_t)(low >> 8);
    mac_address[2] = (uint8_t)(low >> 16);
    mac_address[3] = (uint8_t)(low >> 24);
    mac_address[4] = (uint8_t)high;
    mac_address[5] = (uint8_t)(high >> 8);
    uint8_t any = 0U, all = 0xFFU;
    for (uint32_t i = 0; i < 6U; ++i) {
        any |= mac_address[i];
        all &= mac_address[i];
    }
    return any != 0U && all != 0xFFU && (mac_address[0] & 1U) == 0U;
}

bool asteroid_e1000_init(const asteroid_pci_device_t *device,
                         const asteroid_pci_bar_t *bar) {
    if (device_initialized || device == NULL || bar == NULL ||
        device->vendor_id != E1000_VENDOR_ID ||
        device->device_id != E1000_DEVICE_ID) return false;

    active_device = *device;
    pci_device_valid = true;
    uint32_t command_status;
    if (!asteroid_pci_config_read32(device->bus, device->device,
                                    device->function, 0x04U,
                                    &command_status)) return false;
    original_pci_command = (uint16_t)command_status;

    if (!map_mmio(bar) || !allocate_dma_resources()) return false;

    uint16_t memory_only_command = (uint16_t)(
        (original_pci_command | 0x0002U) & (uint16_t)~0x0005U);
    if (!asteroid_pci_config_write16(device->bus, device->device,
                                     device->function, 0x04U,
                                     memory_only_command)) return false;

    if (!register_write(E1000_REG_IMC, 0xFFFFFFFFU)) return false;
    uint32_t control;
    if (!register_read(E1000_REG_CTRL, &control) ||
        !register_write(E1000_REG_CTRL, control | E1000_CTRL_RST) ||
        !wait_register_clear(E1000_REG_CTRL, E1000_CTRL_RST) ||
        !register_write(E1000_REG_IMC, 0xFFFFFFFFU) ||
        !read_mac_address() || !configure_rings()) return false;

    __asm__ volatile ("mfence" : : : "memory");
    uint16_t bus_master_command = (uint16_t)(memory_only_command | 0x0004U);
    if (!asteroid_pci_config_write16(device->bus, device->device,
                                     device->function, 0x04U,
                                     bus_master_command)) return false;

    if (!register_write(E1000_REG_TIPG, 0x0060200AU) ||
        !register_write(E1000_REG_TCTL, 0x0004010AU) ||
        !register_write(E1000_REG_RCTL,
                        E1000_RCTL_ENABLE | E1000_RCTL_BROADCAST_ACCEPT |
                        E1000_RCTL_STRIP_CRC)) return false;

    __asm__ volatile ("mfence" : : : "memory");
    device_initialized = true;
    return true;
}

void asteroid_e1000_shutdown(void) {
    if (mmio_base != NULL) {
        (void)register_write(E1000_REG_IMC, 0xFFFFFFFFU);
        (void)register_write(E1000_REG_RCTL, 0U);
        (void)register_write(E1000_REG_TCTL, 0U);
        __asm__ volatile ("mfence" : : : "memory");
    }
    if (pci_device_valid) {
        uint16_t safe_command = (uint16_t)(
            original_pci_command & (uint16_t)~0x0007U);
        (void)asteroid_pci_config_write16(active_device.bus,
                                          active_device.device,
                                          active_device.function, 0x04U,
                                          safe_command);
    }
    free_dma_resources();
    unmap_mmio();
    pci_device_valid = false;
    device_initialized = false;
    original_pci_command = 0U;
    rx_next = tx_next = 0U;
    for (uint32_t i = 0; i < 6U; ++i) mac_address[i] = 0U;
}

bool asteroid_e1000_get_mac(uint8_t mac[6]) {
    if (!device_initialized || mac == NULL) return false;
    for (uint32_t i = 0; i < 6U; ++i) mac[i] = mac_address[i];
    return true;
}

bool asteroid_e1000_link_up(void) {
    uint32_t status;
    return device_initialized &&
           register_read(E1000_REG_STATUS, &status) &&
           (status & E1000_STATUS_LINK_UP) != 0U;
}

bool asteroid_e1000_transmit(const uint8_t *frame, uint32_t length) {
    if (!device_initialized || frame == NULL || length == 0U ||
        length > E1000_TX_BUFFER_SIZE) return false;
    volatile e1000_tx_descriptor_t *descriptor = &tx_ring[tx_next];
    if ((descriptor->status & E1000_TXD_STATUS_DD) == 0U) return false;

    uint32_t wire_length = length < 60U ? 60U : length;
    memory_copy(tx_buffers[tx_next], frame, length);
    if (wire_length > length)
        memory_zero((uint8_t *)tx_buffers[tx_next] + length,
                    wire_length - length);
    descriptor->length = (uint16_t)wire_length;
    descriptor->command = E1000_TXD_CMD_EOP | E1000_TXD_CMD_IFCS |
                          E1000_TXD_CMD_RS;
    descriptor->status = 0U;
    uint32_t submitted = tx_next;
    tx_next = (tx_next + 1U) % E1000_RING_COUNT;
    __asm__ volatile ("mfence" : : : "memory");
    if (!register_write(E1000_REG_TDT, tx_next)) return false;

    for (uint32_t i = 0; i < 1000000U; ++i) {
        if ((tx_ring[submitted].status & E1000_TXD_STATUS_DD) != 0U)
            return true;
        __asm__ volatile ("pause");
    }
    return false;
}

bool asteroid_e1000_receive(uint8_t *frame, uint32_t capacity,
                            uint32_t *length_out) {
    if (length_out == NULL) return false;
    *length_out = 0U;
    if (!device_initialized || frame == NULL || capacity == 0U) return false;

    uint32_t index = rx_next;
    volatile e1000_rx_descriptor_t *descriptor = &rx_ring[index];
    if ((descriptor->status & E1000_RXD_STATUS_DD) == 0U) return false;

    uint32_t length = descriptor->length;
    bool valid = descriptor->errors == 0U && length != 0U &&
                 length <= E1000_RX_BUFFER_SIZE && length <= capacity;
    if (valid) {
        memory_copy(frame, rx_buffers[index], length);
        *length_out = length;
    }
    descriptor->length = 0U;
    descriptor->checksum = 0U;
    descriptor->errors = 0U;
    descriptor->status = 0U;
    rx_next = (index + 1U) % E1000_RING_COUNT;
    __asm__ volatile ("mfence" : : : "memory");
    (void)register_write(E1000_REG_RDT, index);
    return valid;
}
