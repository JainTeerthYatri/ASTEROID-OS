#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <limine.h>
#include <asteroid/compositor.h>

static uint32_t read_pixel(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int main(void) {
    uint8_t pixels[4U * 4U * 4U] = {0};
    struct limine_framebuffer fake = {
        .address = pixels, .width = 4, .height = 4, .pitch = 16,
        .bpp = 32, .memory_model = LIMINE_FRAMEBUFFER_RGB,
        .red_mask_size = 8, .red_mask_shift = 16,
        .green_mask_size = 8, .green_mask_shift = 8,
        .blue_mask_size = 8, .blue_mask_shift = 0
    };
    asteroid_framebuffer_t fb;
    assert(asteroid_framebuffer_init(&fb, &fake));
    assert(asteroid_framebuffer_clear(&fb, 0, 0, 255));

    const uint32_t layer[] = {
        0x00FF0000U, 0xFFFF0000U,
        0x8000FF00U, 0xFF000000U
    };
    asteroid_ui_surface_t surface = {
        .pixels = layer, .width = 2, .height = 2, .stride_pixels = 2
    };
    assert(asteroid_compositor_blit(&fb, &surface, 1, 1));
    assert(read_pixel(pixels + (1U * 4U + 1U) * 4U) == 0x00FFU);
    assert(read_pixel(pixels + (1U * 4U + 2U) * 4U) == 0x00FF0000U);
    assert(read_pixel(pixels + (2U * 4U + 1U) * 4U) == 0x0000807FU);
    assert(read_pixel(pixels + (2U * 4U + 2U) * 4U) == 0xFF000000U);

    const uint32_t clipped[] = {0xFFFFFFFFU, 0xFFFFFFFFU,
                                0xFFFFFFFFU, 0xFFFFFFFFU};
    surface.pixels = clipped;
    assert(asteroid_compositor_blit(&fb, &surface, -1, -1));
    assert(read_pixel(pixels) == 0x00FFFFFFU);

    surface.stride_pixels = 1;
    assert(!asteroid_compositor_blit(&fb, &surface, 0, 0));
    surface.stride_pixels = 2;
    surface.pixels = NULL;
    assert(!asteroid_compositor_blit(&fb, &surface, 0, 0));
    surface.pixels = clipped;
    assert(asteroid_compositor_blit(&fb, &surface, 99, 99));
    puts("COMPOSITOR_SURFACE_TESTS_OK");
    return 0;
}
