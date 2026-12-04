#ifndef ASTEROID_GRAPHICS_MATH_H
#define ASTEROID_GRAPHICS_MATH_H
#include <stdbool.h>
#include <stdint.h>

/* Q16.16 signed fixed point. Right-handed world: +X right, +Y up, +Z toward
 * viewer. Matrices are row-major and multiply column vectors (M * v).
 * Arithmetic rejects overflow; point transforms use homogeneous w=1 and a
 * checked perspective divide. No hosted libc or floating-point SIMD required.
 */
#define ASTEROID_GFX_FIXED_ONE ((int32_t)65536)
typedef int32_t asteroid_gfx_fixed_t;
typedef struct { asteroid_gfx_fixed_t x, y, z; } asteroid_gfx_vec3_t;
typedef struct { asteroid_gfx_fixed_t x, y, z, w; } asteroid_gfx_vec4_t;
typedef struct { asteroid_gfx_fixed_t m[4][4]; } asteroid_gfx_mat4_t;

bool asteroid_gfx_fixed_from_int(int32_t value, asteroid_gfx_fixed_t *out);
bool asteroid_gfx_vec3_add(const asteroid_gfx_vec3_t *a, const asteroid_gfx_vec3_t *b, asteroid_gfx_vec3_t *out);
bool asteroid_gfx_vec3_subtract(const asteroid_gfx_vec3_t *a, const asteroid_gfx_vec3_t *b, asteroid_gfx_vec3_t *out);
bool asteroid_gfx_vec3_scale(const asteroid_gfx_vec3_t *vector, asteroid_gfx_fixed_t scalar, asteroid_gfx_vec3_t *out);
bool asteroid_gfx_vec3_dot(const asteroid_gfx_vec3_t *a, const asteroid_gfx_vec3_t *b, asteroid_gfx_fixed_t *out);
void asteroid_gfx_mat4_identity(asteroid_gfx_mat4_t *out);
bool asteroid_gfx_mat4_multiply(const asteroid_gfx_mat4_t *a, const asteroid_gfx_mat4_t *b, asteroid_gfx_mat4_t *out);
bool asteroid_gfx_mat4_transform_vec4(const asteroid_gfx_mat4_t *matrix, const asteroid_gfx_vec4_t *vector, asteroid_gfx_vec4_t *out);
bool asteroid_gfx_mat4_transform_point(const asteroid_gfx_mat4_t *matrix, const asteroid_gfx_vec3_t *point, asteroid_gfx_vec3_t *out);
#endif
