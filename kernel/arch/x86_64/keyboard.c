#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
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
static bool extended_scancode;
static bool left_shift_down;
static bool right_shift_down;
static bool left_ctrl_down;
static bool right_ctrl_down;
static bool left_alt_down;
static bool right_alt_down;
static uint8_t key_modifiers;
static uint8_t pause_bytes_remaining;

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
    extended_scancode = false;
    asteroid_keyboard_decoder_reset();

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


void asteroid_keyboard_decoder_reset(void) {
    extended_scancode = false;
    left_shift_down = false;
    right_shift_down = false;
    left_ctrl_down = false;
    right_ctrl_down = false;
    left_alt_down = false;
    right_alt_down = false;
    key_modifiers = 0U;
    pause_bytes_remaining = 0U;
}

bool asteroid_keyboard_decode_scancode(uint8_t code, asteroid_key_event_t *event) {
    if (event == NULL) return false;
    if (pause_bytes_remaining != 0U) {
        --pause_bytes_remaining;
        return false;
    }
    if (code == 0xE0U) { extended_scancode = true; return false; }
    if (code == 0xE1U) {
        extended_scancode = false;
        pause_bytes_remaining = 5U;
        return false;
    }
    bool pressed = (code & 0x80U) == 0U;
    uint8_t keycode = (uint8_t)(code & 0x7FU);
    bool extended = extended_scancode;
    extended_scancode = false;
    if (!extended && keycode == 0x2AU) {
        left_shift_down = pressed;
        if (left_shift_down || right_shift_down) key_modifiers |= ASTEROID_KEY_MOD_SHIFT;
        else key_modifiers &= (uint8_t)~ASTEROID_KEY_MOD_SHIFT;
    } else if (!extended && keycode == 0x36U) {
        right_shift_down = pressed;
        if (left_shift_down || right_shift_down) key_modifiers |= ASTEROID_KEY_MOD_SHIFT;
        else key_modifiers &= (uint8_t)~ASTEROID_KEY_MOD_SHIFT;
    } else if (keycode == 0x1DU) {
        if (extended) right_ctrl_down = pressed;
        else left_ctrl_down = pressed;
        if (left_ctrl_down || right_ctrl_down) key_modifiers |= ASTEROID_KEY_MOD_CTRL;
        else key_modifiers &= (uint8_t)~ASTEROID_KEY_MOD_CTRL;
    } else if (keycode == 0x38U) {
        if (extended) right_alt_down = pressed;
        else left_alt_down = pressed;
        if (left_alt_down || right_alt_down) key_modifiers |= ASTEROID_KEY_MOD_ALT;
        else key_modifiers &= (uint8_t)~ASTEROID_KEY_MOD_ALT;
    } else if (!extended && keycode == 0x3AU && pressed) {
        key_modifiers ^= ASTEROID_KEY_MOD_CAPS;
    }
    event->keycode = keycode;
    event->pressed = pressed;
    event->extended = extended;
    event->modifiers = key_modifiers;
    return true;
}

bool asteroid_keyboard_read_event(asteroid_key_event_t *event) {
    if (event == NULL) return false;
    uint8_t code;
    while (asteroid_keyboard_read_scancode(&code))
        if (asteroid_keyboard_decode_scancode(code, event)) return true;
    return false;
}

uint32_t asteroid_keyboard_dispatch_pending(asteroid_compositor_t *compositor) {
    if (compositor == NULL) return 0U;
    uint32_t delivered = 0U;
    asteroid_key_event_t event;
    while (asteroid_keyboard_read_event(&event))
        if (asteroid_compositor_dispatch_key(compositor, &event)) ++delivered;
    return delivered;
}

#ifdef ASTEROID_KEYBOARD_TESTING
void asteroid_keyboard_test_enqueue_scancode(uint8_t scancode) {
    enqueue_scancode(scancode);
}
#endif

uint32_t asteroid_keyboard_dropped_scancodes(void) {
    return dropped_scancodes;
}



bool asteroid_keyboard_read_char(char *character) {
    static const char keys[128] = {
        [2]='1',[3]='2',[4]='3',[5]='4',[6]='5',[7]='6',[8]='7',[9]='8',[10]='9',[11]='0',
        [12]='-',[13]='=',[14]=8,[15]=9,[16]='q',[17]='w',[18]='e',[19]='r',[20]='t',
        [21]='y',[22]='u',[23]='i',[24]='o',[25]='p',[26]='[',[27]=']',[28]=10,
        [30]='a',[31]='s',[32]='d',[33]='f',[34]='g',[35]='h',[36]='j',[37]='k',[38]='l',
        [39]=';',[40]=39,[41]=96,[43]=92,[44]='z',[45]='x',[46]='c',[47]='v',
        [48]='b',[49]='n',[50]='m',[51]=44,[52]='.',[53]='/',[57]=32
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

void asteroid_keyboard_shutdown(void) {
    uint8_t mask = inb(PIC1_DATA);
    outb(PIC1_DATA, (uint8_t)(mask | 0x02U));
    (void)controller_command(0xADU);
    read_index = 0U;
    write_index = 0U;
}
