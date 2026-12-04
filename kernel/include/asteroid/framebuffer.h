#ifndef ASTEROID_FRAMEBUFFER_H
#define ASTEROID_FRAMEBUFFER_H

#include <stdbool.h>
#include <stdint.h>
#include <limine.h>

typedef struct {
    volatile uint8_t *address;
    uint64_t width;
    uint64_t height;
    uint64_t pitch;
    uint64_t buffer_size;
    uint8_t bytes_per_pixel;
    uint8_t red_mask_size;
    uint8_t red_mask_shift;
    uint8_t green_mask_size;
    uint8_t green_mask_shift;
    uint8_t blue_mask_size;
    uint8_t blue_mask_shift;
    bool initialized;
} asteroid_framebuffer_t;

bool asteroid_framebuffer_init(asteroid_framebuffer_t *framebuffer,
                               const struct limine_framebuffer *source);
bool asteroid_framebuffer_put_pixel(asteroid_framebuffer_t *framebuffer,
                                    uint64_t x, uint64_t y,
                                    uint8_t red, uint8_t green, uint8_t blue);
bool asteroid_framebuffer_fill_rect(asteroid_framebuffer_t *framebuffer,
                                    uint64_t x, uint64_t y,
                                    uint64_t width, uint64_t height,
                                    uint8_t red, uint8_t green, uint8_t blue);
bool asteroid_framebuffer_clear(asteroid_framebuffer_t *framebuffer,
                                uint8_t red, uint8_t green, uint8_t blue);

#endif
