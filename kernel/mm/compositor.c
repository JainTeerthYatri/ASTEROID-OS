#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <limits.h>
#include <asteroid/compositor.h>

static uint8_t blend_channel(uint8_t source, uint8_t destination,
                             uint8_t alpha) {
    uint32_t inverse = 255U - alpha;
    return (uint8_t)(((uint32_t)source * alpha +
                      (uint32_t)destination * inverse + 127U) / 255U);
}

static bool surface_valid(const asteroid_ui_surface_t *surface) {
    if (surface == NULL || surface->pixels == NULL ||
        surface->width == 0 || surface->height == 0 ||
        surface->width > INT32_MAX || surface->height > INT32_MAX ||
        surface->stride_pixels < surface->width ||
        surface->height > UINT64_MAX / surface->stride_pixels) {
        return false;
    }
    uint64_t last_row = (surface->height - 1U) * surface->stride_pixels;
    return last_row <= UINT64_MAX - surface->width;
}

bool asteroid_compositor_blit(asteroid_framebuffer_t *destination,
                              const asteroid_ui_surface_t *source,
                              int32_t destination_x,
                              int32_t destination_y) {
    if (destination == NULL || !destination->initialized ||
        destination->address == NULL || destination->bytes_per_pixel < 3 ||
        destination->bytes_per_pixel > 4 || !surface_valid(source)) {
        return false;
    }

    int64_t left = destination_x;
    int64_t top = destination_y;
    int64_t right = left + (int64_t)source->width;
    int64_t bottom = top + (int64_t)source->height;

    if (right <= 0 || bottom <= 0 ||
        left >= (int64_t)destination->width ||
        top >= (int64_t)destination->height) {
        return true;
    }

    int64_t clipped_left = left < 0 ? 0 : left;
    int64_t clipped_top = top < 0 ? 0 : top;
    int64_t clipped_right = right > (int64_t)destination->width
        ? (int64_t)destination->width : right;
    int64_t clipped_bottom = bottom > (int64_t)destination->height
        ? (int64_t)destination->height : bottom;

    for (int64_t y = clipped_top; y < clipped_bottom; ++y) {
        uint64_t source_y = (uint64_t)(y - top);
        uint64_t row_offset = source_y * source->stride_pixels;
        for (int64_t x = clipped_left; x < clipped_right; ++x) {
            uint64_t source_x = (uint64_t)(x - left);
            uint32_t pixel = source->pixels[row_offset + source_x];
            uint8_t alpha = (uint8_t)(pixel >> 24);
            if (alpha == 0) continue;

            uint8_t red = (uint8_t)(pixel >> 16);
            uint8_t green = (uint8_t)(pixel >> 8);
            uint8_t blue = (uint8_t)pixel;
            if (alpha != 255) {
                uint64_t offset = (uint64_t)y * destination->pitch +
                                  (uint64_t)x * destination->bytes_per_pixel;
                uint32_t packed = 0;
                for (uint8_t byte = 0; byte < destination->bytes_per_pixel; ++byte)
                    packed |= (uint32_t)destination->address[offset + byte] << (byte * 8U);
                uint32_t rmask = (1U << destination->red_mask_size) - 1U;
                uint32_t gmask = (1U << destination->green_mask_size) - 1U;
                uint32_t bmask = (1U << destination->blue_mask_size) - 1U;
                red = blend_channel(red, (uint8_t)(((packed >> destination->red_mask_shift) & rmask) * 255U / rmask), alpha);
                green = blend_channel(green, (uint8_t)(((packed >> destination->green_mask_shift) & gmask) * 255U / gmask), alpha);
                blue = blend_channel(blue, (uint8_t)(((packed >> destination->blue_mask_shift) & bmask) * 255U / bmask), alpha);
            }
            if (!asteroid_framebuffer_put_pixel(destination, (uint64_t)x,
                                                (uint64_t)y, red, green, blue))
                return false;
        }
    }
    return true;
}

bool asteroid_compositor_init(asteroid_compositor_t *compositor) {
    if (compositor == NULL) return false;
    compositor->count = 0;
    compositor->initialized = true;
    return true;
}

static int32_t find_layer(const asteroid_compositor_t *compositor,
                          uint32_t id) {
    for (uint32_t i = 0; i < compositor->count; ++i)
        if (compositor->layers[i].id == id) return (int32_t)i;
    return -1;
}

bool asteroid_compositor_add_layer(asteroid_compositor_t *compositor,
                                   uint32_t id,
                                   const asteroid_ui_surface_t *surface,
                                   int32_t x, int32_t y) {
    if (compositor == NULL || !compositor->initialized || id == 0 ||
        !surface_valid(surface) ||
        compositor->count >= ASTEROID_COMPOSITOR_MAX_LAYERS ||
        find_layer(compositor, id) >= 0) return false;

    asteroid_compositor_layer_t *layer = &compositor->layers[compositor->count++];
    layer->id = id;
    layer->surface = *surface;
    layer->x = x;
    layer->y = y;
    layer->visible = true;
    return true;
}

bool asteroid_compositor_remove_layer(asteroid_compositor_t *compositor,
                                      uint32_t id) {
    if (compositor == NULL || !compositor->initialized) return false;
    int32_t index = find_layer(compositor, id);
    if (index < 0) return false;
    for (uint32_t i = (uint32_t)index; i + 1U < compositor->count; ++i)
        compositor->layers[i] = compositor->layers[i + 1U];
    --compositor->count;
    return true;
}

bool asteroid_compositor_move_layer(asteroid_compositor_t *compositor,
                                    uint32_t id, int32_t x, int32_t y) {
    if (compositor == NULL || !compositor->initialized) return false;
    int32_t index = find_layer(compositor, id);
    if (index < 0) return false;
    compositor->layers[index].x = x;
    compositor->layers[index].y = y;
    return true;
}

bool asteroid_compositor_set_layer_visible(asteroid_compositor_t *compositor,
                                           uint32_t id, bool visible) {
    if (compositor == NULL || !compositor->initialized) return false;
    int32_t index = find_layer(compositor, id);
    if (index < 0) return false;
    compositor->layers[index].visible = visible;
    return true;
}

bool asteroid_compositor_raise_layer(asteroid_compositor_t *compositor,
                                     uint32_t id) {
    if (compositor == NULL || !compositor->initialized) return false;
    int32_t index = find_layer(compositor, id);
    if (index < 0) return false;
    uint32_t position = (uint32_t)index;
    if (position + 1U == compositor->count) return true;
    asteroid_compositor_layer_t selected = compositor->layers[position];
    for (uint32_t i = position; i + 1U < compositor->count; ++i)
        compositor->layers[i] = compositor->layers[i + 1U];
    compositor->layers[compositor->count - 1U] = selected;
    return true;
}

bool asteroid_compositor_render(asteroid_compositor_t *compositor,
                                asteroid_framebuffer_t *destination) {
    if (compositor == NULL || !compositor->initialized ||
        destination == NULL || !destination->initialized) return false;
    for (uint32_t i = 0; i < compositor->count; ++i) {
        const asteroid_compositor_layer_t *layer = &compositor->layers[i];
        if (layer->visible &&
            !asteroid_compositor_blit(destination, &layer->surface,
                                      layer->x, layer->y)) return false;
    }
    return true;
}
