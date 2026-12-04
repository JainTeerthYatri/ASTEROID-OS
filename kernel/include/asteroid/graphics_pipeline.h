#ifndef ASTEROID_GRAPHICS_PIPELINE_H
#define ASTEROID_GRAPHICS_PIPELINE_H
#include <stdbool.h>
#include <stddef.h>
#include <asteroid/graphics_math.h>

/* Camera basis vectors must be orthonormal in world space. 'forward' points
 * from the camera into the scene. View space looks down -Z.
 *
 * Perspective clip space uses the OpenGL-style right-handed volume:
 * -w <= x,y,z <= w and w > 0. The perspective scales are supplied by the
 * caller (normally cot(vertical_fov/2) and scale/aspect); no trig library is
 * required in the freestanding kernel.
 */
typedef struct {
    asteroid_gfx_vec3_t position;
    asteroid_gfx_vec3_t right;
    asteroid_gfx_vec3_t up;
    asteroid_gfx_vec3_t forward;
} asteroid_gfx_camera_t;

/* A triangle clipped by six planes can produce at most nine vertices.
 * Ten slots are reserved to make intermediate edge insertion bounded. */
#define ASTEROID_GFX_CLIP_MAX_VERTICES 10u
typedef struct {
    asteroid_gfx_vec4_t vertices[ASTEROID_GFX_CLIP_MAX_VERTICES];
    size_t count;
} asteroid_gfx_clip_polygon_t;

bool asteroid_gfx_camera_build_view(const asteroid_gfx_camera_t *camera,
                                    asteroid_gfx_mat4_t *view_out);
bool asteroid_gfx_perspective_build(asteroid_gfx_fixed_t x_scale,
                                    asteroid_gfx_fixed_t y_scale,
                                    asteroid_gfx_fixed_t near_plane,
                                    asteroid_gfx_fixed_t far_plane,
                                    asteroid_gfx_mat4_t *projection_out);
bool asteroid_gfx_clip_point_inside(const asteroid_gfx_vec4_t *clip_point);
/* Sutherland-Hodgman clipping against -w<=x,y,z<=w. Returns false for
 * invalid pointers, arithmetic overflow, or insufficient output capacity.
 * The output is written only after the complete clipped polygon succeeds. */
bool asteroid_gfx_clip_triangle(const asteroid_gfx_vec4_t triangle[3],
                                asteroid_gfx_clip_polygon_t *output);
#endif
