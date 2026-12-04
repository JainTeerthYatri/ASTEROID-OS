#include <asteroid/graphics_pipeline.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#define GFX_BASIS_TOLERANCE ((asteroid_gfx_fixed_t)256)

static bool near_fixed(asteroid_gfx_fixed_t value, asteroid_gfx_fixed_t expected) {
    int64_t delta=(int64_t)value-expected;
    if (delta<0) delta=-delta;
    return delta<=GFX_BASIS_TOLERANCE;
}
static bool negate_fixed(asteroid_gfx_fixed_t value, asteroid_gfx_fixed_t *out) {
    if (out==NULL || value==INT32_MIN) return false;
    *out=-value; return true;
}
static bool basis_valid(const asteroid_gfx_camera_t *camera) {
    asteroid_gfx_fixed_t rr,uu,ff,ru,rf,uf;
    if (!asteroid_gfx_vec3_dot(&camera->right,&camera->right,&rr) ||
        !asteroid_gfx_vec3_dot(&camera->up,&camera->up,&uu) ||
        !asteroid_gfx_vec3_dot(&camera->forward,&camera->forward,&ff) ||
        !asteroid_gfx_vec3_dot(&camera->right,&camera->up,&ru) ||
        !asteroid_gfx_vec3_dot(&camera->right,&camera->forward,&rf) ||
        !asteroid_gfx_vec3_dot(&camera->up,&camera->forward,&uf)) return false;
    return near_fixed(rr,ASTEROID_GFX_FIXED_ONE) &&
           near_fixed(uu,ASTEROID_GFX_FIXED_ONE) &&
           near_fixed(ff,ASTEROID_GFX_FIXED_ONE) &&
           near_fixed(ru,0) && near_fixed(rf,0) && near_fixed(uf,0);
}

bool asteroid_gfx_camera_build_view(const asteroid_gfx_camera_t *camera,
                                    asteroid_gfx_mat4_t *out) {
    asteroid_gfx_mat4_t view;
    asteroid_gfx_fixed_t tx,ty,tz;
    if (camera==NULL || out==NULL || !basis_valid(camera) ||
        !asteroid_gfx_vec3_dot(&camera->right,&camera->position,&tx) ||
        !asteroid_gfx_vec3_dot(&camera->up,&camera->position,&ty) ||
        !asteroid_gfx_vec3_dot(&camera->forward,&camera->position,&tz) ||
        !negate_fixed(tx,&tx) || !negate_fixed(ty,&ty)) return false;
    asteroid_gfx_mat4_identity(&view);
    view.m[0][0]=camera->right.x; view.m[0][1]=camera->right.y; view.m[0][2]=camera->right.z; view.m[0][3]=tx;
    view.m[1][0]=camera->up.x; view.m[1][1]=camera->up.y; view.m[1][2]=camera->up.z; view.m[1][3]=ty;
    if (!negate_fixed(camera->forward.x,&view.m[2][0]) ||
        !negate_fixed(camera->forward.y,&view.m[2][1]) ||
        !negate_fixed(camera->forward.z,&view.m[2][2])) return false;
    view.m[2][3]=tz;
    *out=view;
    return true;
}

bool asteroid_gfx_perspective_build(asteroid_gfx_fixed_t xs,
                                    asteroid_gfx_fixed_t ys,
                                    asteroid_gfx_fixed_t near_z,
                                    asteroid_gfx_fixed_t far_z,
                                    asteroid_gfx_mat4_t *out) {
    asteroid_gfx_mat4_t projection;
    int64_t range, sum, a, ratio, b;
    if (out==NULL || xs<=0 || ys<=0 || near_z<=0 || far_z<=near_z) return false;
    range=(int64_t)far_z-near_z;
    sum=(int64_t)far_z+near_z;
    a=(sum*ASTEROID_GFX_FIXED_ONE)/range;
    ratio=((int64_t)2*far_z*ASTEROID_GFX_FIXED_ONE)/range;
    if (a>INT32_MAX || ratio>INT32_MAX) return false;
    b=(ratio*near_z)/ASTEROID_GFX_FIXED_ONE;
    if (b>INT32_MAX) return false;
    asteroid_gfx_mat4_identity(&projection);
    projection.m[0][0]=xs;
    projection.m[1][1]=ys;
    projection.m[2][2]=-(asteroid_gfx_fixed_t)a;
    projection.m[2][3]=-(asteroid_gfx_fixed_t)b;
    projection.m[3][2]=-ASTEROID_GFX_FIXED_ONE;
    projection.m[3][3]=0;
    *out=projection;
    return true;
}

bool asteroid_gfx_clip_point_inside(const asteroid_gfx_vec4_t *p) {
    if (p==NULL || p->w<=0) return false;
    return (int64_t)p->x>=-(int64_t)p->w && (int64_t)p->x<=p->w &&
           (int64_t)p->y>=-(int64_t)p->w && (int64_t)p->y<=p->w &&
           (int64_t)p->z>=-(int64_t)p->w && (int64_t)p->z<=p->w;
}
