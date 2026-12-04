#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <limine.h>
#include <asteroid/compositor.h>
#include <asteroid/keyboard.h>
#include <asteroid/mouse.h>
#include <asteroid/mouse.h>

typedef struct { uint32_t calls; uint32_t layer; asteroid_key_event_t event; } key_capture_t;
typedef struct { uint32_t calls, layer; asteroid_pointer_event_t event; } pointer_capture_t;
static void capture_pointer(uint32_t layer,const asteroid_pointer_event_t *event,void *context){pointer_capture_t *c=context;assert(c&&event);c->calls++;c->layer=layer;c->event=*event;}
typedef struct { uint32_t calls, layer; asteroid_pointer_event_t event; } pointer_capture_t;
static void capture_pointer(uint32_t layer,const asteroid_pointer_event_t *event,void *context){pointer_capture_t *c=context;assert(c&&event);c->calls++;c->layer=layer;c->event=*event;}
static void capture_key(uint32_t layer, const asteroid_key_event_t *event, void *context) {
    key_capture_t *capture = context;
    assert(capture != NULL && event != NULL);
    ++capture->calls; capture->layer = layer; capture->event = *event;
}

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
    assert(asteroid_framebuffer_clear(&fb, 0, 0, 0));

    const uint32_t alpha_pixels[] = {
        0x00FF0000U, 0xFFFF0000U,
        0x8000FF00U, 0xFF000000U
    };
    asteroid_ui_surface_t alpha_surface = {alpha_pixels, 2, 2, 2};
    assert(asteroid_framebuffer_clear(&fb, 0, 0, 255));
    assert(asteroid_compositor_blit(&fb, &alpha_surface, 1, 1));
    assert(read_pixel(pixels + (1U * 4U + 1U) * 4U) == 0x000000FFU);
    assert(read_pixel(pixels + (1U * 4U + 2U) * 4U) == 0x00FF0000U);
    assert(read_pixel(pixels + (2U * 4U + 1U) * 4U) == 0x0000807FU);
    assert(read_pixel(pixels + (2U * 4U + 2U) * 4U) == 0x00000000U);
    assert(asteroid_compositor_blit(&fb, &alpha_surface, -1, -1));
    assert(!asteroid_compositor_blit(&fb, &(asteroid_ui_surface_t){alpha_pixels, 2, 2, 1}, 0, 0));
    assert(asteroid_compositor_blit(&fb, &alpha_surface, 99, 99));

    const uint32_t red[] = {0xFFFF0000U};
    const uint32_t blue[] = {0xFF0000FFU};
    const uint32_t transparent[] = {0x0000FF00U};
    asteroid_ui_surface_t red_surface = {red, 1, 1, 1};
    asteroid_ui_surface_t blue_surface = {blue, 1, 1, 1};
    asteroid_ui_surface_t transparent_surface = {transparent, 1, 1, 1};

    asteroid_compositor_t compositor;
    assert(asteroid_compositor_init(&compositor));
    asteroid_compositor_damage_t damage;
    bool full_redraw = false;
    assert(asteroid_compositor_take_damage(&compositor, &damage, &full_redraw));
    assert(full_redraw);
    assert(!asteroid_compositor_add_layer(&compositor, 0, &red_surface, 0, 0));
    assert(asteroid_compositor_add_layer(&compositor, 1, &red_surface, 1, 1));
    assert(asteroid_compositor_take_damage(&compositor, &damage, &full_redraw));
    assert(!full_redraw && damage.x == 1 && damage.y == 1 && damage.width == 1 && damage.height == 1);
    assert(asteroid_compositor_add_layer(&compositor, 2, &blue_surface, 1, 1));
    pointer_capture_t pointer_capture = {0};
    assert(asteroid_compositor_set_pointer_handler(&compositor, 2, capture_pointer, &pointer_capture));
    assert(asteroid_compositor_hit_test(&compositor, 1, 1) == 2U);
    assert(asteroid_compositor_hit_test(&compositor, 0, 0) == 0U);
    asteroid_pointer_event_t pointer_event = {1, 1, 1, -1, 1};
    assert(asteroid_compositor_dispatch_pointer(&compositor, &pointer_event));
    assert(pointer_capture.calls == 1U && pointer_capture.layer == 2U);
    assert(pointer_capture.event.x == 0 && pointer_capture.event.y == 0);
    assert(asteroid_compositor_focused_layer(&compositor) == 2U);
    pointer_capture_t pointer_capture = {0};
    assert(asteroid_compositor_set_pointer_handler(&compositor, 2, capture_pointer, &pointer_capture));
    assert(asteroid_compositor_hit_test(&compositor, 1, 1) == 2U);
    assert(asteroid_compositor_hit_test(&compositor, 0, 0) == 0U);
    asteroid_pointer_event_t pointer_event = {1, 1, 1, -1, 1};
    assert(asteroid_compositor_dispatch_pointer(&compositor, &pointer_event));
    assert(pointer_capture.calls == 1U && pointer_capture.layer == 2U);
    assert(pointer_capture.event.x == 0 && pointer_capture.event.y == 0);
    assert(asteroid_compositor_focused_layer(&compositor) == 2U);
    assert(asteroid_compositor_focus_layer(&compositor, 2));
    assert(asteroid_compositor_focused_layer(&compositor) == 2);
    asteroid_keyboard_decoder_reset();
    asteroid_key_event_t decoded;
    assert(!asteroid_keyboard_decode_scancode(0xE0U, &decoded));
    assert(asteroid_keyboard_decode_scancode(0x48U, &decoded));
    assert(decoded.extended && decoded.pressed && decoded.keycode == 0x48U);
    assert(asteroid_keyboard_decode_scancode(0x2AU, &decoded));
    assert((decoded.modifiers & ASTEROID_KEY_MOD_SHIFT) != 0U);
    assert(asteroid_keyboard_decode_scancode(0x36U, &decoded));
    assert(asteroid_keyboard_decode_scancode(0xAAU, &decoded));
    assert((decoded.modifiers & ASTEROID_KEY_MOD_SHIFT) != 0U);
    assert(asteroid_keyboard_decode_scancode(0xB6U, &decoded));
    assert((decoded.modifiers & ASTEROID_KEY_MOD_SHIFT) == 0U);
    assert(asteroid_keyboard_decode_scancode(0x1DU, &decoded));
    assert(!asteroid_keyboard_decode_scancode(0xE0U, &decoded));
    assert(asteroid_keyboard_decode_scancode(0x9DU, &decoded));
    assert((decoded.modifiers & ASTEROID_KEY_MOD_CTRL) != 0U);
    assert(asteroid_keyboard_decode_scancode(0x9DU, &decoded));
    assert((decoded.modifiers & ASTEROID_KEY_MOD_CTRL) == 0U);
    assert(asteroid_keyboard_decode_scancode(0x3AU, &decoded));
    assert((decoded.modifiers & ASTEROID_KEY_MOD_CAPS) != 0U);
    assert(!asteroid_keyboard_decode_scancode(0xE1U, &decoded));
    for (uint32_t i = 0; i < 5U; ++i)
        assert(!asteroid_keyboard_decode_scancode(0x1DU, &decoded));
    assert(asteroid_keyboard_decode_scancode(0x20U, &decoded));
    assert(decoded.keycode == 0x20U && decoded.pressed);
    key_capture_t capture = {0};
    assert(asteroid_compositor_set_key_handler(&compositor, 2, capture_key, &capture));
    asteroid_key_event_t event = {0x1EU, ASTEROID_KEY_MOD_SHIFT, true, false};
    asteroid_keyboard_decoder_reset();
    asteroid_keyboard_test_enqueue_scancode(0x1EU);
    assert(asteroid_keyboard_dispatch_pending(&compositor) == 1U);
    assert(capture.calls == 1 && capture.layer == 2 && capture.event.keycode == 0x1EU);
    assert(asteroid_compositor_focus_layer(&compositor, 1));
    assert(!asteroid_compositor_dispatch_key(&compositor, &event));
    assert(capture.calls == 1);
    assert(asteroid_compositor_focus_layer(&compositor, 2));
    assert(!asteroid_compositor_focus_layer(&compositor, 99));
    assert(!asteroid_compositor_add_layer(&compositor, 2, &red_surface, 0, 0));
    assert(asteroid_compositor_render(&compositor, &fb));
    assert(read_pixel(pixels + (1U * 4U + 1U) * 4U) == 0x000000FFU);

    assert(asteroid_compositor_raise_layer(&compositor, 1));
    assert(asteroid_framebuffer_clear(&fb, 0, 0, 0));
    assert(asteroid_compositor_render(&compositor, &fb));
    assert(read_pixel(pixels + (1U * 4U + 1U) * 4U) == 0x00FF0000U);

    assert(asteroid_compositor_set_layer_visible(&compositor, 2, false));
    assert(asteroid_compositor_focused_layer(&compositor) == 0);
    assert(!asteroid_compositor_dispatch_key(&compositor, &event));
    assert(capture.calls == 1);
    assert(!asteroid_compositor_focus_layer(&compositor, 2));
    assert(asteroid_compositor_hit_test(&compositor, 1, 1) == 1U);
    pointer_event = (asteroid_pointer_event_t){0, 0, 0, 0, 1};
    assert(!asteroid_compositor_dispatch_pointer(&compositor, &pointer_event));
    assert(asteroid_compositor_focused_layer(&compositor) == 0U);
    assert(asteroid_compositor_hit_test(&compositor, 1, 1) == 1U);
    pointer_event = (asteroid_pointer_event_t){0, 0, 0, 0, 1};
    assert(!asteroid_compositor_dispatch_pointer(&compositor, &pointer_event));
    assert(asteroid_compositor_focused_layer(&compositor) == 0U);
    assert(asteroid_framebuffer_clear(&fb, 0, 0, 0));
    assert(asteroid_compositor_render(&compositor, &fb));
    assert(read_pixel(pixels + (1U * 4U + 1U) * 4U) == 0x00FF0000U);

    assert(asteroid_compositor_move_layer(&compositor, 1, 3, 3));
    bool saw_old = false, saw_new = false;
    while (asteroid_compositor_take_damage(&compositor, &damage, &full_redraw)) {
        assert(!full_redraw);
        if (damage.x == 1 && damage.y == 1) saw_old = true;
        if (damage.x == 3 && damage.y == 3) saw_new = true;
    }
    assert(saw_old && saw_new);
    assert(asteroid_framebuffer_clear(&fb, 0, 0, 0));
    assert(asteroid_compositor_render(&compositor, &fb));
    assert(read_pixel(pixels + (3U * 4U + 3U) * 4U) == 0x00FF0000U);
    assert(asteroid_compositor_focus_layer(&compositor, 1));
    assert(asteroid_compositor_remove_layer(&compositor, 1));
    assert(asteroid_compositor_focused_layer(&compositor) == 0);
    assert(!asteroid_compositor_dispatch_key(&compositor, &event));
    assert(capture.calls == 1);
    assert(!asteroid_compositor_remove_layer(&compositor, 1));

    assert(asteroid_compositor_add_layer(&compositor, 3,
                                         &transparent_surface, -1, -1));
    assert(asteroid_compositor_set_layer_visible(&compositor, 3, false));
    assert(asteroid_compositor_render(&compositor, &fb));

    asteroid_ui_surface_t invalid = {red, (uint64_t)INT32_MAX + 1U, 1, (uint64_t)INT32_MAX + 1U};
    assert(!asteroid_compositor_add_layer(&compositor, 4, &invalid, 0, 0));

    for (uint32_t id = 10; id < 24; ++id)
        assert(asteroid_compositor_add_layer(&compositor, id,
                                             &red_surface, 0, 0));
    assert(compositor.count == ASTEROID_COMPOSITOR_MAX_LAYERS);
    assert(!asteroid_compositor_add_layer(&compositor, 24,
                                          &red_surface, 0, 0));
    asteroid_mouse_decoder_t mouse_decoder = {.x = 50, .y = 40};
    asteroid_pointer_event_t mouse_event;
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0x00U, 100U, 80U, &mouse_event));
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0x09U, 100U, 80U, &mouse_event));
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0x05U, 100U, 80U, &mouse_event));
    assert(asteroid_mouse_decode_byte(&mouse_decoder, 0xFEU, 100U, 80U, &mouse_event));
    assert(mouse_event.x == 49 && mouse_event.y == 39 && mouse_event.buttons == 1U);
    mouse_decoder.x = 0; mouse_decoder.y = 0; mouse_decoder.packet_index = 0;
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0x28U, 100U, 80U, &mouse_event));
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0xFFU, 100U, 80U, &mouse_event));
    assert(asteroid_mouse_decode_byte(&mouse_decoder, 0xFFU, 100U, 80U, &mouse_event));
    assert(mouse_event.x == 0 && mouse_event.y == 0);
    asteroid_mouse_decoder_t mouse_decoder = {.x = 50, .y = 40};
    asteroid_pointer_event_t mouse_event;
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0x00U, 100U, 80U, &mouse_event));
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0x29U, 100U, 80U, &mouse_event));
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0x05U, 100U, 80U, &mouse_event));
    assert(asteroid_mouse_decode_byte(&mouse_decoder, 0xFEU, 100U, 80U, &mouse_event));
    assert(mouse_event.x == 55 && mouse_event.y == 42 && mouse_event.buttons == 1U);
    mouse_decoder.x = 0; mouse_decoder.y = 0; mouse_decoder.packet_index = 0;
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0x38U, 100U, 80U, &mouse_event));
    assert(!asteroid_mouse_decode_byte(&mouse_decoder, 0xFFU, 100U, 80U, &mouse_event));
    assert(asteroid_mouse_decode_byte(&mouse_decoder, 0xFFU, 100U, 80U, &mouse_event));
    assert(mouse_event.x == 0 && mouse_event.y == 1);
    puts("COMPOSITOR_LAYER_TESTS_OK");
    return 0;
}
