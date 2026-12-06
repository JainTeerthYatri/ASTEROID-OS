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
    compositor->focused_layer_id = 0U;
    compositor->damage_count = 0;
    compositor->full_damage = true;
    compositor->initialized = true;
    return true;
}

static bool damage_touches(const asteroid_compositor_damage_t *a,
                           const asteroid_compositor_damage_t *b) {
    int64_t ar = a->x + (int64_t)a->width;
    int64_t ab = a->y + (int64_t)a->height;
    int64_t br = b->x + (int64_t)b->width;
    int64_t bb = b->y + (int64_t)b->height;
    return a->x <= br && b->x <= ar && a->y <= bb && b->y <= ab;
}

static void damage_add(asteroid_compositor_t *compositor,
                       int32_t x, int32_t y,
                       uint64_t width, uint64_t height) {
    if (width == 0U || height == 0U || compositor->full_damage) return;
    asteroid_compositor_damage_t next = {x, y, width, height};
    for (uint32_t i = 0; i < compositor->damage_count; ) {
        asteroid_compositor_damage_t *current = &compositor->damage[i];
        if (!damage_touches(current, &next)) { ++i; continue; }
        int64_t left = current->x < next.x ? current->x : next.x;
        int64_t top = current->y < next.y ? current->y : next.y;
        int64_t right_a = current->x + (int64_t)current->width;
        int64_t right_b = next.x + (int64_t)next.width;
        int64_t bottom_a = current->y + (int64_t)current->height;
        int64_t bottom_b = next.y + (int64_t)next.height;
        int64_t right = right_a > right_b ? right_a : right_b;
        int64_t bottom = bottom_a > bottom_b ? bottom_a : bottom_b;
        next.x = left;
        next.y = top;
        next.width = (uint64_t)(right - left);
        next.height = (uint64_t)(bottom - top);
        compositor->damage[i] = compositor->damage[--compositor->damage_count];
        i = 0U;
    }
    if (compositor->damage_count == ASTEROID_COMPOSITOR_MAX_DAMAGE) {
        compositor->damage_count = 0U;
        compositor->full_damage = true;
        return;
    }
    compositor->damage[compositor->damage_count++] = next;
}

static void damage_layer(asteroid_compositor_t *compositor,
                         const asteroid_compositor_layer_t *layer) {
    if (layer->visible)
        damage_add(compositor, layer->x, layer->y,
                   layer->surface.width, layer->surface.height);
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
    layer->key_handler = NULL;
    layer->key_context = NULL;
    layer->pointer_handler = NULL;
    layer->pointer_context = NULL;
    damage_layer(compositor, layer);
    return true;
}

bool asteroid_compositor_remove_layer(asteroid_compositor_t *compositor,
                                      uint32_t id) {
    if (compositor == NULL || !compositor->initialized) return false;
    int32_t index = find_layer(compositor, id);
    if (index < 0) return false;
    damage_layer(compositor, &compositor->layers[index]);
    if (compositor->focused_layer_id == id) compositor->focused_layer_id = 0U;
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
    damage_layer(compositor, &compositor->layers[index]);
    compositor->layers[index].x = x;
    compositor->layers[index].y = y;
    damage_layer(compositor, &compositor->layers[index]);
    return true;
}

bool asteroid_compositor_set_layer_visible(asteroid_compositor_t *compositor,
                                           uint32_t id, bool visible) {
    if (compositor == NULL || !compositor->initialized) return false;
    int32_t index = find_layer(compositor, id);
    if (index < 0) return false;
    damage_layer(compositor, &compositor->layers[index]);
    compositor->layers[index].visible = visible;
    if (!visible && compositor->focused_layer_id == id)
        compositor->focused_layer_id = 0U;
    damage_layer(compositor, &compositor->layers[index]);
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
    damage_layer(compositor, &selected);
    for (uint32_t i = position + 1U; i < compositor->count; ++i)
        damage_layer(compositor, &compositor->layers[i]);
    for (uint32_t i = position; i + 1U < compositor->count; ++i)
        compositor->layers[i] = compositor->layers[i + 1U];
    compositor->layers[compositor->count - 1U] = selected;
    return true;
}

bool asteroid_compositor_focus_layer(asteroid_compositor_t *compositor,
                                     uint32_t id) {
    if (compositor == NULL || !compositor->initialized) return false;
    if (id == 0U) {
        compositor->focused_layer_id = 0U;
        return true;
    }
    int32_t index = find_layer(compositor, id);
    if (index < 0 || !compositor->layers[index].visible) return false;
    compositor->focused_layer_id = id;
    return true;
}

uint32_t asteroid_compositor_focused_layer(const asteroid_compositor_t *compositor) {
    if (compositor == NULL || !compositor->initialized) return 0U;
    return compositor->focused_layer_id;
}

bool asteroid_compositor_set_key_handler(asteroid_compositor_t *compositor,
                                         uint32_t id,
                                         asteroid_layer_key_handler_t handler,
                                         void *context) {
    if (compositor == NULL || !compositor->initialized) return false;
    int32_t index = find_layer(compositor, id);
    if (index < 0) return false;
    compositor->layers[index].key_handler = handler;
    compositor->layers[index].key_context = handler != NULL ? context : NULL;
    return true;
}

bool asteroid_compositor_dispatch_key(asteroid_compositor_t *compositor,
                                      const asteroid_key_event_t *event) {
    if (compositor == NULL || !compositor->initialized || event == NULL) return false;
    uint32_t focused = compositor->focused_layer_id;
    if (focused == 0U) return false;
    int32_t index = find_layer(compositor, focused);
    if (index < 0) {
        compositor->focused_layer_id = 0U;
        return false;
    }
    asteroid_compositor_layer_t *layer = &compositor->layers[index];
    if (!layer->visible) {
        compositor->focused_layer_id = 0U;
        return false;
    }
    if (layer->key_handler == NULL) return false;
    layer->key_handler(layer->id, event, layer->key_context);
    return true;
}

bool asteroid_compositor_take_damage(asteroid_compositor_t *compositor,
                                     asteroid_compositor_damage_t *damage,
                                     bool *full_redraw) {
    if (compositor == NULL || !compositor->initialized ||
        damage == NULL || full_redraw == NULL) return false;
    *full_redraw = compositor->full_damage;
    if (compositor->full_damage) {
        compositor->full_damage = false;
        compositor->damage_count = 0U;
        return true;
    }
    if (compositor->damage_count == 0U) return false;
    *damage = compositor->damage[0];
    for (uint32_t i = 0; i + 1U < compositor->damage_count; ++i)
        compositor->damage[i] = compositor->damage[i + 1U];
    --compositor->damage_count;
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

bool asteroid_compositor_set_pointer_handler(asteroid_compositor_t *compositor,
                                              uint32_t id,
                                              asteroid_layer_pointer_handler_t handler,
                                              void *context) {
    if (compositor == NULL || !compositor->initialized) return false;
    int32_t index = find_layer(compositor, id);
    if (index < 0) return false;
    compositor->layers[index].pointer_handler = handler;
    compositor->layers[index].pointer_context = handler != NULL ? context : NULL;
    return true;
}

uint32_t asteroid_compositor_hit_test(const asteroid_compositor_t *compositor,
                                      int32_t x, int32_t y) {
    if (compositor == NULL || !compositor->initialized) return 0U;
    for (uint32_t n = compositor->count; n > 0U; --n) {
        const asteroid_compositor_layer_t *layer = &compositor->layers[n - 1U];
        int64_t right = (int64_t)layer->x + (int64_t)layer->surface.width;
        int64_t bottom = (int64_t)layer->y + (int64_t)layer->surface.height;
        if (layer->visible && (int64_t)x >= layer->x && (int64_t)y >= layer->y &&
            (int64_t)x < right && (int64_t)y < bottom) return layer->id;
    }
    return 0U;
}

bool asteroid_compositor_dispatch_pointer(asteroid_compositor_t *compositor,
                                           const asteroid_pointer_event_t *event) {
    if (compositor == NULL || !compositor->initialized || event == NULL) return false;
    uint32_t target = asteroid_compositor_hit_test(compositor, event->x, event->y);
    if ((event->buttons & 0x01U) != 0U) {
        if (target != 0U) {
            if (!asteroid_compositor_focus_layer(compositor, target) ||
                !asteroid_compositor_raise_layer(compositor, target)) return false;
        } else {
            (void)asteroid_compositor_focus_layer(compositor, 0U);
        }
    }
    if (target == 0U) return false;
    int32_t index = find_layer(compositor, target);
    if (index < 0) return false;
    asteroid_compositor_layer_t *layer = &compositor->layers[index];
    if (!layer->visible || layer->pointer_handler == NULL) return false;
    asteroid_pointer_event_t local = *event;
    local.x -= layer->x;
    local.y -= layer->y;
    layer->pointer_handler(layer->id, &local, layer->pointer_context);
    return true;
}
