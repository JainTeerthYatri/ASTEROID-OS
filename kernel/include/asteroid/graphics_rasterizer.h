#ifndef ASTEROID_GRAPHICS_RASTERIZER_H
#define ASTEROID_GRAPHICS_RASTERIZER_H

#include <stdbool.h>
#include <stdint.h>

/* Screen-space coordinates are integer pixel coordinates. Depth is Q16.16
 * in [0,1], with smaller values closer to the camera. Colors are 0x00RRGGBB.
 * The caller owns both buffers; stride is measured in uint32_t elements.
 */
typedef struct {
    int32_t x;
    int32_t y;
    int32_t depth;
} asteroid_gfx_screen_vertex_t;

typedef struct {
    uint32_t *color;
    uint32_t *depth;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
} asteroid_gfx_raster_target_t;

#define ASTEROID_GFX_RASTER_MAX_DIMENSION 32768u
#define ASTEROID_GFX_DEPTH_CLEAR UINT32_MAX

/* Draws a filled, constant-color triangle. Uses integer edge functions,
 * inclusive edge coverage, and a caller-provided depth buffer. Returns false
 * for invalid targets, unsafe dimensions/strides, or invalid vertex ranges.
 */
bool asteroid_gfx_rasterize_triangle(asteroid_gfx_raster_target_t *target,
                                     const asteroid_gfx_screen_vertex_t triangle[3],
                                     uint32_t color);

#endif
