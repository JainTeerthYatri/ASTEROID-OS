#ifndef ASTEROID_COMPOSITOR_H
#define ASTEROID_COMPOSITOR_H

#include <stdbool.h>
#include <stdint.h>
#include <asteroid/framebuffer.h>

#define ASTEROID_COMPOSITOR_MAX_LAYERS 16U
#define ASTEROID_COMPOSITOR_MAX_DAMAGE 32U

/* Caller-owned, tightly or loosely packed 0xAARRGGBB source surface. */
typedef struct {
    const uint32_t *pixels;
    uint64_t width;
    uint64_t height;
    uint64_t stride_pixels;
} asteroid_ui_surface_t;

typedef struct {
    uint8_t keycode;
    uint8_t modifiers;
    bool pressed;
    bool extended;
} asteroid_key_event_t;

typedef void (*asteroid_layer_key_handler_t)(uint32_t layer_id, const asteroid_key_event_t *event, void *context);
typedef struct { int32_t x, y, delta_x, delta_y; uint8_t buttons; } asteroid_pointer_event_t;
typedef void (*asteroid_layer_pointer_handler_t)(uint32_t layer_id, const asteroid_pointer_event_t *event, void *context);

typedef struct {
    uint32_t id;
    asteroid_ui_surface_t surface;
    int32_t x;
    int32_t y;
    bool visible;
    asteroid_layer_key_handler_t key_handler;
    void *key_context;
    asteroid_layer_pointer_handler_t pointer_handler;
    void *pointer_context;
} asteroid_compositor_layer_t;

typedef struct {
    int64_t x;
    int64_t y;
    uint64_t width;
    uint64_t height;
} asteroid_compositor_damage_t;

/* Layers are stored back-to-front; the last layer is visually on top. */
typedef struct {
    asteroid_compositor_layer_t layers[ASTEROID_COMPOSITOR_MAX_LAYERS];
    uint32_t count;
    uint32_t focused_layer_id;
    asteroid_compositor_damage_t damage[ASTEROID_COMPOSITOR_MAX_DAMAGE];
    uint32_t damage_count;
    bool full_damage;
    bool initialized;
} asteroid_compositor_t;

/* Alpha-composite one source surface. No allocation is performed. */
bool asteroid_compositor_blit(asteroid_framebuffer_t *destination,
                              const asteroid_ui_surface_t *source,
                              int32_t destination_x,
                              int32_t destination_y);

bool asteroid_compositor_init(asteroid_compositor_t *compositor);
bool asteroid_compositor_add_layer(asteroid_compositor_t *compositor,
                                   uint32_t id,
                                   const asteroid_ui_surface_t *surface,
                                   int32_t x, int32_t y);
bool asteroid_compositor_remove_layer(asteroid_compositor_t *compositor,
                                      uint32_t id);
bool asteroid_compositor_move_layer(asteroid_compositor_t *compositor,
                                    uint32_t id, int32_t x, int32_t y);
bool asteroid_compositor_set_layer_visible(asteroid_compositor_t *compositor,
                                           uint32_t id, bool visible);
bool asteroid_compositor_raise_layer(asteroid_compositor_t *compositor,
                                     uint32_t id);
bool asteroid_compositor_focus_layer(asteroid_compositor_t *compositor,
                                     uint32_t id);
uint32_t asteroid_compositor_focused_layer(const asteroid_compositor_t *compositor);
bool asteroid_compositor_set_key_handler(asteroid_compositor_t *compositor, uint32_t id, asteroid_layer_key_handler_t handler, void *context);
bool asteroid_compositor_dispatch_key(asteroid_compositor_t *compositor, const asteroid_key_event_t *event);
bool asteroid_compositor_set_pointer_handler(asteroid_compositor_t *compositor, uint32_t id, asteroid_layer_pointer_handler_t handler, void *context);
uint32_t asteroid_compositor_hit_test(const asteroid_compositor_t *compositor, int32_t x, int32_t y);
bool asteroid_compositor_dispatch_pointer(asteroid_compositor_t *compositor, const asteroid_pointer_event_t *event);
bool asteroid_compositor_take_damage(asteroid_compositor_t *compositor,
                                     asteroid_compositor_damage_t *damage,
                                     bool *full_redraw);
bool asteroid_compositor_render(asteroid_compositor_t *compositor,
                                asteroid_framebuffer_t *destination);

#endif
