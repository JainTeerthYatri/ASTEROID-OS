#include <asteroid/graphics_math.h>
#include <stddef.h>
#include <stdint.h>
typedef __int128 asteroid_gfx_wide_t;

static bool fixed_from_wide(asteroid_gfx_wide_t value, asteroid_gfx_fixed_t *out) {
    if (out == NULL) return false;
    value /= (asteroid_gfx_wide_t)ASTEROID_GFX_FIXED_ONE;
    if (value > INT32_MAX || value < INT32_MIN) return false;
    *out = (asteroid_gfx_fixed_t)value;
    return true;
}
static bool checked_add(asteroid_gfx_fixed_t a, asteroid_gfx_fixed_t b, asteroid_gfx_fixed_t *out) {
    int64_t value = (int64_t)a + b;
    if (out == NULL || value > INT32_MAX || value < INT32_MIN) return false;
    *out = (asteroid_gfx_fixed_t)value; return true;
}
static bool checked_sub(asteroid_gfx_fixed_t a, asteroid_gfx_fixed_t b, asteroid_gfx_fixed_t *out) {
    int64_t value = (int64_t)a - b;
    if (out == NULL || value > INT32_MAX || value < INT32_MIN) return false;
    *out = (asteroid_gfx_fixed_t)value; return true;
}
bool asteroid_gfx_fixed_from_int(int32_t value, asteroid_gfx_fixed_t *out) {
    if (out == NULL || value > 32767 || value < -32768) return false;
    *out = (asteroid_gfx_fixed_t)((int64_t)value * ASTEROID_GFX_FIXED_ONE); return true;
}
bool asteroid_gfx_vec3_add(const asteroid_gfx_vec3_t *a, const asteroid_gfx_vec3_t *b, asteroid_gfx_vec3_t *out) {
    asteroid_gfx_vec3_t r;
    if (!a || !b || !out || !checked_add(a->x,b->x,&r.x) || !checked_add(a->y,b->y,&r.y) || !checked_add(a->z,b->z,&r.z)) return false;
    *out=r; return true;
}
bool asteroid_gfx_vec3_subtract(const asteroid_gfx_vec3_t *a, const asteroid_gfx_vec3_t *b, asteroid_gfx_vec3_t *out) {
    asteroid_gfx_vec3_t r;
    if (!a || !b || !out || !checked_sub(a->x,b->x,&r.x) || !checked_sub(a->y,b->y,&r.y) || !checked_sub(a->z,b->z,&r.z)) return false;
    *out=r; return true;
}
bool asteroid_gfx_vec3_scale(const asteroid_gfx_vec3_t *v, asteroid_gfx_fixed_t s, asteroid_gfx_vec3_t *out) {
    asteroid_gfx_vec3_t r;
    if (!v || !out || !fixed_from_wide((asteroid_gfx_wide_t)v->x*s,&r.x) ||
        !fixed_from_wide((asteroid_gfx_wide_t)v->y*s,&r.y) || !fixed_from_wide((asteroid_gfx_wide_t)v->z*s,&r.z)) return false;
    *out=r; return true;
}
bool asteroid_gfx_vec3_dot(const asteroid_gfx_vec3_t *a, const asteroid_gfx_vec3_t *b, asteroid_gfx_fixed_t *out) {
    if (!a || !b || !out) return false;
    asteroid_gfx_wide_t sum=(asteroid_gfx_wide_t)a->x*b->x+(asteroid_gfx_wide_t)a->y*b->y+(asteroid_gfx_wide_t)a->z*b->z;
    return fixed_from_wide(sum,out);
}
void asteroid_gfx_mat4_identity(asteroid_gfx_mat4_t *out) {
    if (!out) return;
    for (size_t r=0;r<4;r++) for (size_t c=0;c<4;c++) out->m[r][c]=(r==c)?ASTEROID_GFX_FIXED_ONE:0;
}
bool asteroid_gfx_mat4_multiply(const asteroid_gfx_mat4_t *a, const asteroid_gfx_mat4_t *b, asteroid_gfx_mat4_t *out) {
    asteroid_gfx_mat4_t r;
    if (!a || !b || !out) return false;
    for (size_t row=0;row<4;row++) for (size_t col=0;col<4;col++) {
        asteroid_gfx_wide_t sum=0;
        for (size_t k=0;k<4;k++) sum+=(asteroid_gfx_wide_t)a->m[row][k]*b->m[k][col];
        if (!fixed_from_wide(sum,&r.m[row][col])) return false;
    }
    *out=r; return true;
}
bool asteroid_gfx_mat4_transform_point(const asteroid_gfx_mat4_t *m, const asteroid_gfx_vec3_t *p, asteroid_gfx_vec3_t *out) {
    asteroid_gfx_fixed_t v[4], t[4]; asteroid_gfx_vec3_t r;
    if (!m || !p || !out) return false;
    v[0]=p->x; v[1]=p->y; v[2]=p->z; v[3]=ASTEROID_GFX_FIXED_ONE;
    for (size_t row=0;row<4;row++) {
        asteroid_gfx_wide_t sum=0;
        for (size_t col=0;col<4;col++) sum+=(asteroid_gfx_wide_t)m->m[row][col]*v[col];
        if (!fixed_from_wide(sum,&t[row])) return false;
    }
    if (t[3]==0) return false;
    if (t[3]==ASTEROID_GFX_FIXED_ONE) { r.x=t[0]; r.y=t[1]; r.z=t[2]; }
    else {
        /* Q16.16 numerator fits signed 64-bit; avoid a libgcc 128-bit divide. */
        int64_t x=(int64_t)t[0]*ASTEROID_GFX_FIXED_ONE/t[3];
        int64_t y=(int64_t)t[1]*ASTEROID_GFX_FIXED_ONE/t[3];
        int64_t z=(int64_t)t[2]*ASTEROID_GFX_FIXED_ONE/t[3];
        if (x>INT32_MAX||x<INT32_MIN||y>INT32_MAX||y<INT32_MIN||z>INT32_MAX||z<INT32_MIN) return false;
        r.x=(int32_t)x; r.y=(int32_t)y; r.z=(int32_t)z;
    }
    *out=r; return true;
}
