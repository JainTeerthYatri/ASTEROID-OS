#ifndef ASTEROID_KEYBOARD_H
#define ASTEROID_KEYBOARD_H
#include <stdbool.h>
#include <stdint.h>
#include <asteroid/compositor.h>
#define ASTEROID_KEYBOARD_BUFFER_CAPACITY 128U
#define ASTEROID_KEY_MOD_SHIFT 0x01U
#define ASTEROID_KEY_MOD_CTRL 0x02U
#define ASTEROID_KEY_MOD_ALT 0x04U
#define ASTEROID_KEY_MOD_CAPS 0x08U
bool asteroid_keyboard_init(void);
void asteroid_keyboard_shutdown(void);
void asteroid_keyboard_interrupt(void);
bool asteroid_keyboard_read_scancode(uint8_t *scancode);
bool asteroid_keyboard_read_event(asteroid_key_event_t *event);
void asteroid_keyboard_decoder_reset(void);
bool asteroid_keyboard_decode_scancode(uint8_t scancode, asteroid_key_event_t *event);
uint32_t asteroid_keyboard_dispatch_pending(asteroid_compositor_t *compositor);
bool asteroid_keyboard_read_char(char *character);
#ifdef ASTEROID_KEYBOARD_TESTING
void asteroid_keyboard_test_enqueue_scancode(uint8_t scancode);
#endif
uint32_t asteroid_keyboard_dropped_scancodes(void);
#endif
