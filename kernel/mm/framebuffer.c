#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <asteroid/framebuffer.h>

static bool channel_mask(uint8_t size, uint8_t shift, uint16_t bpp,
                         uint32_t *mask_out) {
    if (size == 0 || size > 8 || shift >= bpp ||
        (uint16_t)shift + (uint16_t)size > bpp) {
        return false;
    }

    uint32_t low_mask = (1U << size) - 1U;
    *mask_out = low_mask << shift;
    return true;
}

static uint32_t scale_channel(uint8_t value, uint8_t size) {
    uint32_t maximum = (1U << size) - 1U;
    return ((uint32_t)value * maximum + 127U) / 255U;
}

bool asteroid_framebuffer_init(asteroid_framebuffer_t *framebuffer,
                               const struct limine_framebuffer *source) {
    if (framebuffer == NULL) {
        return false;
    }

    framebuffer->initialized = false;
    framebuffer->address = NULL;
    framebuffer->width = 0;
    framebuffer->height = 0;
    framebuffer->pitch = 0;
    framebuffer->buffer_size = 0;
    framebuffer->bytes_per_pixel = 0;

    if (source == NULL || source->address == NULL ||
        source->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        (source->bpp != 24 && source->bpp != 32) ||
        source->width == 0 || source->height == 0) {
        return false;
    }

    uint8_t bytes_per_pixel = (uint8_t)(source->bpp / 8U);
    if (source->width > UINT64_MAX / bytes_per_pixel) {
        return false;
    }

    uint64_t minimum_pitch = source->width * bytes_per_pixel;
    if (source->pitch < minimum_pitch ||
        source->height > UINT64_MAX / source->pitch) {
        return false;
    }

    uint32_t red_mask, green_mask, blue_mask;
    if (!channel_mask(source->red_mask_size, source->red_mask_shift,
                      source->bpp, &red_mask) ||
        !channel_mask(source->green_mask_size, source->green_mask_shift,
                      source->bpp, &green_mask) ||
        !channel_mask(source->blue_mask_size, source->blue_mask_shift,
                      source->bpp, &blue_mask) ||
        (red_mask & green_mask) != 0 ||
        (red_mask & blue_mask) != 0 ||
        (green_mask & blue_mask) != 0) {
        return false;
    }

    framebuffer->address = (volatile uint8_t *)source->address;
    framebuffer->width = source->width;
    framebuffer->height = source->height;
    framebuffer->pitch = source->pitch;
    framebuffer->buffer_size = source->pitch * source->height;
    framebuffer->bytes_per_pixel = bytes_per_pixel;
    framebuffer->red_mask_size = source->red_mask_size;
    framebuffer->red_mask_shift = source->red_mask_shift;
    framebuffer->green_mask_size = source->green_mask_size;
    framebuffer->green_mask_shift = source->green_mask_shift;
    framebuffer->blue_mask_size = source->blue_mask_size;
    framebuffer->blue_mask_shift = source->blue_mask_shift;
    framebuffer->initialized = true;
    return true;
}

bool asteroid_framebuffer_put_pixel(asteroid_framebuffer_t *framebuffer,
                                    uint64_t x, uint64_t y,
                                    uint8_t red, uint8_t green, uint8_t blue) {
    if (framebuffer == NULL || !framebuffer->initialized ||
        framebuffer->address == NULL ||
        x >= framebuffer->width || y >= framebuffer->height) {
        return false;
    }

    uint64_t row_offset = y * framebuffer->pitch;
    uint64_t pixel_offset = x * framebuffer->bytes_per_pixel;
    if (row_offset > framebuffer->buffer_size ||
        pixel_offset > framebuffer->pitch ||
        (uint64_t)framebuffer->bytes_per_pixel >
            framebuffer->pitch - pixel_offset ||
        row_offset > framebuffer->buffer_size - pixel_offset -
            framebuffer->bytes_per_pixel) {
        return false;
    }

    uint32_t pixel =
        (scale_channel(red, framebuffer->red_mask_size) <<
         framebuffer->red_mask_shift) |
        (scale_channel(green, framebuffer->green_mask_size) <<
         framebuffer->green_mask_shift) |
        (scale_channel(blue, framebuffer->blue_mask_size) <<
         framebuffer->blue_mask_shift);

    volatile uint8_t *destination = framebuffer->address + row_offset + pixel_offset;
    for (uint8_t i = 0; i < framebuffer->bytes_per_pixel; i++) {
        destination[i] = (uint8_t)(pixel >> (i * 8U));
    }
    return true;
}

bool asteroid_framebuffer_fill_rect(asteroid_framebuffer_t *framebuffer,
                                    uint64_t x, uint64_t y,
                                    uint64_t width, uint64_t height,
                                    uint8_t red, uint8_t green, uint8_t blue) {
    if (framebuffer == NULL || !framebuffer->initialized) {
        return false;
    }
    if (width == 0 || height == 0 || x >= framebuffer->width ||
        y >= framebuffer->height) {
        return true;
    }

    uint64_t clipped_width = framebuffer->width - x;
    uint64_t clipped_height = framebuffer->height - y;
    if (width < clipped_width) clipped_width = width;
    if (height < clipped_height) clipped_height = height;

    for (uint64_t row = 0; row < clipped_height; row++) {
        for (uint64_t column = 0; column < clipped_width; column++) {
            if (!asteroid_framebuffer_put_pixel(framebuffer, x + column,
                                                y + row, red, green, blue)) {
                return false;
            }
        }
    }
    return true;
}

bool asteroid_framebuffer_clear(asteroid_framebuffer_t *framebuffer,
                                uint8_t red, uint8_t green, uint8_t blue) {
    if (framebuffer == NULL || !framebuffer->initialized) {
        return false;
    }
    return asteroid_framebuffer_fill_rect(framebuffer, 0, 0,
        framebuffer->width, framebuffer->height, red, green, blue);
}
