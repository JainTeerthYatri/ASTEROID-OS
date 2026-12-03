#include <stdbool.h>
#include <stdint.h>
#include <asteroid/keyboard.h>

#define PS2_DATA       0x60U
#define PS2_STATUS     0x64U
#define PS2_COMMAND    0x64U
#define PIC1_COMMAND   0x20U
#define PIC1_DATA      0x21U
#define PS2_OUTPUT_FULL 0x01U
#define PS2_INPUT_FULL  0x02U
#define PS2_ACK         0xFAU

static volatile uint8_t scancode_buffer[ASTEROID_KEYBOARD_BUFFER_CAPACITY];
static volatile uint32_t read_index;
static volatile uint32_t write_index;
static volatile uint32_t dropped_scancodes;

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static bool wait_input_clear(void) {
    for (uint32_t i = 0; i < 100000U; i++) {
        if ((inb(PS2_STATUS) & PS2_INPUT_FULL) == 0U) return true;
        __asm__ volatile ("pause");
    }
    return false;
}

static bool wait_output_full(void) {
    for (uint32_t i = 0; i < 100000U; i++) {
        if ((inb(PS2_STATUS) & PS2_OUTPUT_FULL) != 0U) return true;
        __asm__ volatile ("pause");
    }
    return false;
}

static bool controller_command(uint8_t command) {
    if (!wait_input_clear()) return false;
    outb(PS2_COMMAND, command);
    return true;
}

static bool controller_data(uint8_t data) {
    if (!wait_input_clear()) return false;
    outb(PS2_DATA, data);
    return true;
}

static void enqueue_scancode(uint8_t code) {
    uint32_t next = (write_index + 1U) & (ASTEROID_KEYBOARD_BUFFER_CAPACITY - 1U);
    if (next == read_index) {
        dropped_scancodes++;
        return;
    }
    scancode_buffer[write_index] = code;
    write_index = next;
}

bool asteroid_keyboard_init(void) {
    read_index = 0;
    write_index = 0;
    dropped_scancodes = 0;

    /* Disable the first PS/2 port while configuring its controller. */
    if (!controller_command(0xADU)) return false;
    while ((inb(PS2_STATUS) & PS2_OUTPUT_FULL) != 0U) (void)inb(PS2_DATA);

    if (!controller_command(0x20U) || !wait_output_full()) return false;
    uint8_t config = inb(PS2_DATA);
    config |= 0x01U;   /* Enable IRQ1 from the first PS/2 port. */
    config &= (uint8_t)~0x10U; /* Enable the first PS/2 clock. */
    if (!controller_command(0x60U) || !controller_data(config)) return false;

    if (!controller_command(0xAEU)) return false;
    if (!controller_data(0xF4U) || !wait_output_full()) return false;
    uint8_t response = inb(PS2_DATA);
    if (response != PS2_ACK) return false;

    /* Preserve the PIT IRQ0 mask and enable only keyboard IRQ1 as well. */
    uint8_t mask = inb(PIC1_DATA);
    outb(PIC1_DATA, (uint8_t)(mask & (uint8_t)~0x02U));
    return true;
}

void asteroid_keyboard_interrupt(void) {
    if ((inb(PS2_STATUS) & PS2_OUTPUT_FULL) != 0U) {
        enqueue_scancode(inb(PS2_DATA));
    }
    outb(PIC1_COMMAND, 0x20U);
}

bool asteroid_keyboard_read_scancode(uint8_t *scancode) {
    if (scancode == 0 || read_index == write_index) return false;
    *scancode = scancode_buffer[read_index];
    read_index = (read_index + 1U) & (ASTEROID_KEYBOARD_BUFFER_CAPACITY - 1U);
    return true;
}

uint32_t asteroid_keyboard_dropped_scancodes(void) {
    return dropped_scancodes;
}


bool asteroid_keyboard_read_char(char *character) {
    static const char keys[128] = {
        [2]='1',[3]='2',[4]='3',[5]='4',[6]='5',[7]='6',[8]='7',[9]='8',[10]='9',[11]='0',
        [12]='-',[13]='=',[14]='\\b',[15]='\\t',[16]='q',[17]='w',[18]='e',[19]='r',[20]='t',
        [21]='y',[22]='u',[23]='i',[24]='o',[25]='p',[26]='[',[27]=']',[28]='\\n',
        [30]='a',[31]='s',[32]='d',[33]='f',[34]='g',[35]='h',[36]='j',[37]='k',[38]='l',
        [39]=';',[40]='\\'',[41]='`',[43]='\\\\',[44]='z',[45]='x',[46]='c',[47]='v',
        [48]='b',[49]='n',[50]='m',[51]=',',[52]='.',[53]='/',[57]=' '
    };
    if (character == NULL) return false;
    uint8_t code;
    while (asteroid_keyboard_read_scancode(&code)) {
        if ((code & 0x80U) != 0U) continue;
        if (code < sizeof(keys) && keys[code] != 0) {
            *character = keys[code];
            return true;
        }
    }
    return false;
}


bool asteroid_keyboard_read_char(char *character) {
    static const char keys[128] = {
        [2]='1',[3]='2',[4]='3',[5]='4',[6]='5',[7]='6',[8]='7',[9]='8',[10]='9',[11]='0',
        [12]='-',[13]='=',[14]='\\b',[15]='\\t',[16]='q',[17]='w',[18]='e',[19]='r',[20]='t',
        [21]='y',[22]='u',[23]='i',[24]='o',[25]='p',[26]='[',[27]=']',[28]='\\n',
        [30]='a',[31]='s',[32]='d',[33]='f',[34]='g',[35]='h',[36]='j',[37]='k',[38]='l',
        [39]=';',[40]=39,[41]='`',[43]=92,[44]='z',[45]='x',[46]='c',[47]='v',
        [48]='b',[49]='n',[50]='m',[51]=',[',[52]='.',[53]='/',[57]=' '
    };
    if (character == NULL) return false;
    uint8_t code;
    while (asteroid_keyboard_read_scancode(&code)) {
        if ((code & 0x80U) != 0U) continue;
        if (code < sizeof(keys) && keys[code] != 0) {
            *character = keys[code];
            return true;
        }
    }
    return false;
}
