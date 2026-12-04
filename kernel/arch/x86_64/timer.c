#include <stdint.h>
#include <asteroid/timer.h>

#define PIT_INPUT_HZ 1193182U
#define PIC1_COMMAND 0x20U
#define PIC1_DATA    0x21U
#define PIC2_COMMAND 0xA0U
#define PIC2_DATA    0xA1U
#define PIT_CHANNEL0 0x40U
#define PIT_COMMAND  0x43U

static volatile uint64_t ticks;

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline void io_wait(void) {
    /* Traditional 8259/PIT I/O delay; port 0x80 is the POST delay port. */
    outb(0x80U, 0U);
}

static void pic_remap(void) {
    /* Keep every IRQ masked while the PIC is being reprogrammed. */
    outb(PIC1_DATA, 0xFFU);
    outb(PIC2_DATA, 0xFFU);

    outb(PIC1_COMMAND, 0x11U); io_wait();
    outb(PIC2_COMMAND, 0x11U); io_wait();
    outb(PIC1_DATA, 0x20U);    io_wait();
    outb(PIC2_DATA, 0x28U);    io_wait();
    outb(PIC1_DATA, 0x04U);    io_wait();
    outb(PIC2_DATA, 0x02U);    io_wait();
    outb(PIC1_DATA, 0x01U);    io_wait();
    outb(PIC2_DATA, 0x01U);    io_wait();

    /* Do not enable IRQ0 until the PIT has been programmed. */
    outb(PIC1_DATA, 0xFFU);
    outb(PIC2_DATA, 0xFFU);
}

void asteroid_timer_init(uint32_t frequency) {
    if (frequency == 0U || frequency > PIT_INPUT_HZ) {
        return;
    }

    ticks = 0;
    pic_remap();

    uint32_t divisor = PIT_INPUT_HZ / frequency;
    if (divisor == 0U) {
        divisor = 1U;
    } else if (divisor > 0xFFFFU) {
        divisor = 0xFFFFU;
    }

    /* Channel 0, lobyte/hibyte, mode 3 (square wave), binary counter. */
    outb(PIT_COMMAND, 0x36U);
    io_wait();
    outb(PIT_CHANNEL0, (uint8_t)(divisor & 0xFFU));
    io_wait();
    outb(PIT_CHANNEL0, (uint8_t)((divisor >> 8) & 0xFFU));
    io_wait();

    /* Clear any stale master-PIC request, then unmask only IRQ0. */
    outb(PIC1_COMMAND, 0x20U);
    outb(PIC1_DATA, 0xFEU);
    outb(PIC2_DATA, 0xFFU);
}

void asteroid_timer_interrupt(void) {
    ticks++;
    outb(PIC1_COMMAND, 0x20U);
}

uint64_t asteroid_timer_ticks(void) {
    return ticks;
}

void asteroid_timer_shutdown(void) {
    uint8_t mask = inb(PIC1_DATA);
    outb(PIC1_DATA, (uint8_t)(mask | 0x01U));
}
