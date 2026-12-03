#ifndef ASTEROID_KEYBOARD_H
#define ASTEROID_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

#define ASTEROID_KEYBOARD_BUFFER_CAPACITY 128U

bool asteroid_keyboard_init(void);
void asteroid_keyboard_interrupt(void);
bool asteroid_keyboard_read_scancode(uint8_t *scancode);
bool asteroid_keyboard_read_char(char *character);\nbool asteroid_keyboard_read_char(char *character);
uint32_t asteroid_keyboard_dropped_scancodes(void);

#endif
