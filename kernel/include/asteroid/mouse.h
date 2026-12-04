#ifndef ASTEROID_MOUSE_H
#define ASTEROID_MOUSE_H
#include <stdbool.h>
#include <stdint.h>
#include <asteroid/compositor.h>
#define ASTEROID_MOUSE_BUFFER_CAPACITY 32U
typedef struct {
    uint8_t packet[3];
    uint8_t packet_index;
    int32_t x, y;
    uint8_t buttons;
} asteroid_mouse_decoder_t;
bool asteroid_mouse_decode_byte(asteroid_mouse_decoder_t *decoder, uint8_t byte,
                                uint32_t screen_width, uint32_t screen_height,
                                asteroid_pointer_event_t *event);
bool asteroid_mouse_init(uint32_t screen_width, uint32_t screen_height);
void asteroid_mouse_shutdown(void);
void asteroid_mouse_interrupt(void);
bool asteroid_mouse_read_event(asteroid_pointer_event_t *event);
uint32_t asteroid_mouse_dispatch_pending(asteroid_compositor_t *compositor);
uint32_t asteroid_mouse_dropped_events(void);
#ifdef ASTEROID_MOUSE_TESTING
void asteroid_mouse_test_reset(uint32_t width, uint32_t height);
bool asteroid_mouse_test_feed(uint8_t byte, asteroid_pointer_event_t *event);
#endif
#endif
