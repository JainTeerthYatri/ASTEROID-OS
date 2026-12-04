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

bool asteroid_compositor_blit(asteroid_framebuffer_t *destination,
                              const asteroid_ui_surface_t *source,
                              int32_t destination_x,
                              int32_t destination_y) {
    if (destination == NULL || source == NULL ||
        !destination->initialized || source->pixels == NULL ||
        source->width == 0 || source->height == 0 ||
        source->stride_pixels < source->width ||
        source->height > UINT64_MAX / source->stride_pixels) {
        return false;
    }

    uint64_t last_row = (source->height - 1U) * source->stride_pixels;
    if (last_row > UINT64_MAX - source->width) return false;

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
                /* Read the destination in RGB space through its validated masks. */
                uint64_t offset = (uint64_t)y * destination->pitch +
                                  (uint64_t)x * destination->bytes_per_pixel;
                uint32_t packed = 0;
                for (uint8_t byte = 0; byte < destination->bytes_per_pixel; ++byte)
                    packed |= (uint32_t)destination->address[offset + byte] << (byte * 8U);
                uint32_t rmask = ((1U << destination->red_mask_size) - 1U);
                uint32_t gmask = ((1U << destination->green_mask_size) - 1U);
                uint32_t bmask = ((1U << destination->blue_mask_size) - 1U);
                uint8_t dr = (uint8_t)(((packed >> destination->red_mask_shift) & rmask) * 255U / rmask);
                uint8_t dg = (uint8_t)(((packed >> destination->green_mask_shift) & gmask) * 255U / gmask);
                uint8_t db = (uint8_t)(((packed >> destination->blue_mask_shift) & bmask) * 255U / bmask);
                red = blend_channel(red, dr, alpha);
                green = blend_channel(green, dg, alpha);
                blue = blend_channel(blue, db, alpha);
            }
            if (!asteroid_framebuffer_put_pixel(destination, (uint64_t)x,
                                                (uint64_t)y, red, green, blue))
                return false;
        }
    }
    return true;
}
