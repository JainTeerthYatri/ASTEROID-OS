#include <asteroid/graphics_rasterizer.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#define SCREEN_COORD_LIMIT 65535

static int64_t edge_value(const asteroid_gfx_screen_vertex_t *a,
                          const asteroid_gfx_screen_vertex_t *b,
                          int32_t x, int32_t y) {
    return ((int64_t)b->x - a->x) * ((int64_t)y - a->y) -
           ((int64_t)b->y - a->y) * ((int64_t)x - a->x);
}

static bool vertex_valid(const asteroid_gfx_screen_vertex_t *v) {
    return v->x >= -SCREEN_COORD_LIMIT && v->x <= SCREEN_COORD_LIMIT &&
           v->y >= -SCREEN_COORD_LIMIT && v->y <= SCREEN_COORD_LIMIT &&
           v->depth >= 0 && v->depth <= 65536;
}

bool asteroid_gfx_rasterize_triangle(asteroid_gfx_raster_target_t *target,
                                     const asteroid_gfx_screen_vertex_t input[3],
                                     uint32_t color) {
    asteroid_gfx_screen_vertex_t v[3];
    int64_t area;
    int32_t min_x, max_x, min_y, max_y;
    if (target == NULL || input == NULL || target->color == NULL ||
        target->depth == NULL || target->width == 0 || target->height == 0 ||
        target->width > ASTEROID_GFX_RASTER_MAX_DIMENSION ||
        target->height > ASTEROID_GFX_RASTER_MAX_DIMENSION ||
        target->stride < target->width ||
        (uint64_t)target->stride * target->height > SIZE_MAX) {
        return false;
    }
    for (size_t i = 0; i < 3; ++i) {
        if (!vertex_valid(&input[i])) return false;
        v[i] = input[i];
    }

    area = edge_value(&v[0], &v[1], v[2].x, v[2].y);
    if (area == 0) return true;
    if (area < 0) {
        asteroid_gfx_screen_vertex_t swap = v[1];
        v[1] = v[2];
        v[2] = swap;
        area = -area;
    }

    min_x = v[0].x;
    max_x = v[0].x;
    min_y = v[0].y;
    max_y = v[0].y;
    for (size_t i = 1; i < 3; ++i) {
        if (v[i].x < min_x) min_x = v[i].x;
        if (v[i].x > max_x) max_x = v[i].x;
        if (v[i].y < min_y) min_y = v[i].y;
        if (v[i].y > max_y) max_y = v[i].y;
    }
    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (max_x >= (int32_t)target->width) max_x = (int32_t)target->width - 1;
    if (max_y >= (int32_t)target->height) max_y = (int32_t)target->height - 1;
    if (min_x > max_x || min_y > max_y) return true;

    for (int32_t y = min_y; y <= max_y; ++y) {
        for (int32_t x = min_x; x <= max_x; ++x) {
            int64_t w0 = edge_value(&v[1], &v[2], x, y);
            int64_t w1 = edge_value(&v[2], &v[0], x, y);
            int64_t w2 = edge_value(&v[0], &v[1], x, y);
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;

            /* Convex weights are non-negative and sum to area. With depth
             * constrained to [0,1] Q16.16 this weighted sum is bounded. */
            int64_t weighted_depth =
                w0 * v[0].depth + w1 * v[1].depth + w2 * v[2].depth;
            uint32_t depth = (uint32_t)(weighted_depth / area);
            size_t index = (size_t)y * target->stride + (size_t)x;
            if (depth < target->depth[index]) {
                target->depth[index] = depth;
                target->color[index] = color & 0x00FFFFFFu;
            }
        }
    }
    return true;
}
