#ifndef ASTEROID_COMPOSITOR_H
#define ASTEROID_COMPOSITOR_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/framebuffer.h>

/* Caller-owned, tightly or loosely packed 0xAARRGGBB source surface. */
typedef struct {
    const uint32_t *pixels;
    uint64_t width;
    uint64_t height;
    uint64_t stride_pixels;
} asteroid_ui_surface_t;

/*
 * Alpha-composite a source surface onto the framebuffer.
 * Destination coordinates are signed so surfaces may be partially off-screen.
 * The source is never modified and no memory is allocated.
 */
bool asteroid_compositor_blit(asteroid_framebuffer_t *destination,
                              const asteroid_ui_surface_t *source,
                              int32_t destination_x,
                              int32_t destination_y);

#endif
