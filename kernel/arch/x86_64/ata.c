#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/block.h>

#define ATA_IO 0x1F0U
#define ATA_CONTROL 0x3F6U
#define ATA_DATA (ATA_IO + 0U)
#define ATA_ERROR (ATA_IO + 1U)
#define ATA_SECCOUNT (ATA_IO + 2U)
#define ATA_LBA0 (ATA_IO + 3U)
#define ATA_LBA1 (ATA_IO + 4U)
#define ATA_LBA2 (ATA_IO + 5U)
#define ATA_DRIVE (ATA_IO + 6U)
#define ATA_STATUS (ATA_IO + 7U)
#define ATA_COMMAND (ATA_IO + 7U)
#define ATA_CMD_IDENTIFY 0xECU
#define ATA_CMD_READ 0x20U
#define ATA_CMD_WRITE 0x30U
#define ATA_CMD_FLUSH 0xE7U
#define ATA_STATUS_ERR 0x01U
#define ATA_STATUS_DRQ 0x08U
#define ATA_STATUS_DF 0x20U
#define ATA_STATUS_DRDY 0x40U
#define ATA_STATUS_BSY 0x80U
#define ATA_POLL_LIMIT 1000000U
#define ATA_LBA28_LIMIT 0x10000000ULL

static uint32_t ata_sector_count;

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
static inline void outw(uint16_t port, uint16_t value) {
    __asm__ volatile ("outw %0, %1" : : "a"(value), "Nd"(port));
}
static inline uint16_t inw(uint16_t port) {
    uint16_t value;
    __asm__ volatile ("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
static void io_delay(void) {
    (void)inb(ATA_CONTROL); (void)inb(ATA_CONTROL);
    (void)inb(ATA_CONTROL); (void)inb(ATA_CONTROL);
}
static bool wait_not_busy(void) {
    for (uint32_t i = 0; i < ATA_POLL_LIMIT; i++) {
        uint8_t status = inb(ATA_STATUS);
        if (status == 0xFFU || status == 0U) return false;
        if ((status & ATA_STATUS_BSY) == 0) return true;
    }
    return false;
}
static bool wait_data(void) {
    for (uint32_t i = 0; i < ATA_POLL_LIMIT; i++) {
        uint8_t status = inb(ATA_STATUS);
        if (status == 0xFFU || status == 0U ||
            (status & (ATA_STATUS_ERR | ATA_STATUS_DF)) != 0) return false;
        if ((status & ATA_STATUS_BSY) == 0 && (status & ATA_STATUS_DRQ) != 0)
            return true;
    }
    return false;
}
static bool valid_range(uint64_t lba, uint32_t count) {
    return count != 0 && lba < ata_sector_count &&
           (uint64_t)count <= (uint64_t)ata_sector_count - lba &&
           lba < ATA_LBA28_LIMIT && (uint64_t)count <= ATA_LBA28_LIMIT - lba;
}
static bool ata_read(asteroid_block_device_t *device, uint64_t lba,
                     uint32_t count, void *buffer) {
    if (device == NULL || buffer == NULL || !valid_range(lba, count)) return false;
    uint16_t *out = (uint16_t *)buffer;
    for (uint32_t sector = 0; sector < count; sector++) {
        uint32_t current = (uint32_t)(lba + sector);
        if (!wait_not_busy()) return false;
        outb(ATA_DRIVE, (uint8_t)(0xE0U | ((current >> 24) & 0x0FU)));
        io_delay();
        outb(ATA_SECCOUNT, 1U);
        outb(ATA_LBA0, (uint8_t)current);
        outb(ATA_LBA1, (uint8_t)(current >> 8));
        outb(ATA_LBA2, (uint8_t)(current >> 16));
        outb(ATA_COMMAND, ATA_CMD_READ);
        if (!wait_data()) return false;
        for (uint32_t i = 0; i < 256U; i++) *out++ = inw(ATA_DATA);
        io_delay();
    }
    return true;
}
static bool ata_write(asteroid_block_device_t *device, uint64_t lba,
                      uint32_t count, const void *buffer) {
    if (device == NULL || buffer == NULL || !valid_range(lba, count)) return false;
    const uint16_t *in = (const uint16_t *)buffer;
    for (uint32_t sector = 0; sector < count; sector++) {
        uint32_t current = (uint32_t)(lba + sector);
        if (!wait_not_busy()) return false;
        outb(ATA_DRIVE, (uint8_t)(0xE0U | ((current >> 24) & 0x0FU)));
        io_delay();
        outb(ATA_SECCOUNT, 1U);
        outb(ATA_LBA0, (uint8_t)current);
        outb(ATA_LBA1, (uint8_t)(current >> 8));
        outb(ATA_LBA2, (uint8_t)(current >> 16));
        outb(ATA_COMMAND, ATA_CMD_WRITE);
        if (!wait_data()) return false;
        for (uint32_t i = 0; i < 256U; i++) outw(ATA_DATA, *in++);
        if (!wait_not_busy()) return false;
        uint8_t status = inb(ATA_STATUS);
        if ((status & (ATA_STATUS_ERR | ATA_STATUS_DF)) != 0) return false;
    }
    return true;
}
static bool ata_wait_ready(void) {
    for (uint32_t i = 0; i < ATA_POLL_LIMIT; i++) {
        uint8_t status = inb(ATA_STATUS);
        if (status == 0xFFU || status == 0U) return false;
        if ((status & ATA_STATUS_BSY) == 0 &&
            (status & ATA_STATUS_DRDY) != 0) return true;
    }
    return false;
}
static bool ata_flush(asteroid_block_device_t *device) {
    if (device == NULL) return false;
    /* QEMU and real ATA devices may briefly report the previous command's
       completion/error state while the channel settles. Retry the flush
       command, but never report success unless the device completes it
       without ERR/DF. */
    for (uint32_t attempt = 0; attempt < 3U; attempt++) {
        if (!wait_not_busy()) continue;
        outb(ATA_DRIVE, 0xE0U);
        io_delay();
        if (!ata_wait_ready()) continue;
        outb(ATA_COMMAND, ATA_CMD_FLUSH);
        if (!wait_not_busy()) continue;
        uint8_t status = inb(ATA_STATUS);
        if ((status & (ATA_STATUS_ERR | ATA_STATUS_DF)) == 0) return true;
        (void)inb(ATA_ERROR);
        io_delay();
    }
    return false;
}
bool asteroid_ata_primary_master_init(asteroid_block_device_t *device) {
    if (device == NULL) return false;
    ata_sector_count = 0;
    outb(ATA_DRIVE, 0xA0U);
    io_delay();
    outb(ATA_SECCOUNT, 0U);
    outb(ATA_LBA0, 0U);
    outb(ATA_LBA1, 0U);
    outb(ATA_LBA2, 0U);
    outb(ATA_COMMAND, ATA_CMD_IDENTIFY);
    if (inb(ATA_STATUS) == 0U || inb(ATA_STATUS) == 0xFFU || !wait_not_busy())
        return false;
    if (inb(ATA_LBA1) != 0U || inb(ATA_LBA2) != 0U || !wait_data())
        return false;
    uint16_t identify[256];
    for (uint32_t i = 0; i < 256U; i++) identify[i] = inw(ATA_DATA);
    if ((identify[49] & (1U << 9)) == 0) return false;
    uint32_t sectors = (uint32_t)identify[60] |
                       ((uint32_t)identify[61] << 16);
    if (sectors < 64U || sectors > ATA_LBA28_LIMIT) return false;
    ata_sector_count = sectors;
    device->name = "ata-primary-master";
    device->sector_count = sectors;
    device->sector_size = ASTEROID_BLOCK_SECTOR_SIZE;
    device->read_sectors = ata_read;
    device->write_sectors = ata_write;
    device->flush = ata_flush;
    device->context = NULL;
    device->read_only_mapping = NULL;
    device->read_only_mapping_size = 0U;
    return true;
}

void asteroid_ata_primary_master_shutdown(asteroid_block_device_t *device) {
    if (device == NULL) return;
    if (device->flush != NULL) (void)device->flush(device);
    device->name = NULL;
    device->sector_count = 0U;
    device->sector_size = 0U;
    device->read_sectors = NULL;
    device->write_sectors = NULL;
    device->flush = NULL;
    device->context = NULL;
    device->read_only_mapping = NULL;
    device->read_only_mapping_size = 0U;
    ata_sector_count = 0U;
}
