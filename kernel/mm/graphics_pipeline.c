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

/* Plane distances are non-negative on the inside. Widen before negation so
 * INT32_MIN is safe. Plane order: left, right, bottom, top, near, far. */
static int64_t clip_distance(const asteroid_gfx_vec4_t *v, unsigned plane) {
    switch (plane) {
        case 0: return (int64_t)v->x + v->w;
        case 1: return (int64_t)v->w - v->x;
        case 2: return (int64_t)v->y + v->w;
        case 3: return (int64_t)v->w - v->y;
        case 4: return (int64_t)v->z + v->w;
        default:return (int64_t)v->w - v->z;
    }
}

/* Interpolate in Q16.16, then snap the constrained coordinate exactly onto
 * the active plane. Snapping prevents truncation from leaving an intersection
 * one fixed-point unit outside the plane that generated it. */
static bool clip_intersection(const asteroid_gfx_vec4_t *a,
                              const asteroid_gfx_vec4_t *b,
                              int64_t da, int64_t db, unsigned plane,
                              asteroid_gfx_vec4_t *out) {
    int64_t denominator=da-db;
    int64_t av[4]={a->x,a->y,a->z,a->w};
    int64_t bv[4]={b->x,b->y,b->z,b->w};
    int32_t result[4];
    if (denominator==0 || out==NULL || plane>=6u) return false;
    int64_t t=(da*(int64_t)ASTEROID_GFX_FIXED_ONE)/denominator;
    for (unsigned i=0;i<4;i++) {
        int64_t delta=bv[i]-av[i];
        int64_t value=av[i]+(delta*t)/ASTEROID_GFX_FIXED_ONE;
        if (value>INT32_MAX || value<INT32_MIN) return false;
        result[i]=(int32_t)value;
    }
    switch (plane) {
        case 0: result[0]=(int32_t)(-(int64_t)result[3]); break;
        case 1: result[0]=result[3]; break;
        case 2: result[1]=(int32_t)(-(int64_t)result[3]); break;
        case 3: result[1]=result[3]; break;
        case 4: result[2]=(int32_t)(-(int64_t)result[3]); break;
        default:result[2]=result[3]; break;
    }
    *out=(asteroid_gfx_vec4_t){result[0],result[1],result[2],result[3]};
    return true;
}

static bool append_vertex(asteroid_gfx_vec4_t *vertices, size_t *count,
                          const asteroid_gfx_vec4_t *vertex) {
    if (*count>=ASTEROID_GFX_CLIP_MAX_VERTICES) return false;
    vertices[(*count)++]=*vertex;
    return true;
}

bool asteroid_gfx_clip_triangle(const asteroid_gfx_vec4_t triangle[3],
                                asteroid_gfx_clip_polygon_t *output) {
    asteroid_gfx_vec4_t a[ASTEROID_GFX_CLIP_MAX_VERTICES];
    asteroid_gfx_vec4_t b[ASTEROID_GFX_CLIP_MAX_VERTICES];
    size_t count=3;
    if (triangle==NULL || output==NULL) return false;
    for (size_t i=0;i<3;i++) a[i]=triangle[i];

    for (unsigned plane=0;plane<6;plane++) {
        size_t next_count=0;
        if (count==0) break;
        for (size_t i=0;i<count;i++) {
            const asteroid_gfx_vec4_t *current=&a[i];
            const asteroid_gfx_vec4_t *previous=&a[(i+count-1u)%count];
            int64_t dc=clip_distance(current,plane);
            int64_t dp=clip_distance(previous,plane);
            bool current_inside=dc>=0, previous_inside=dp>=0;
            if (current_inside!=previous_inside) {
                asteroid_gfx_vec4_t intersection;
                if (!clip_intersection(previous,current,dp,dc,plane,&intersection) ||
                    !append_vertex(b,&next_count,&intersection)) return false;
            }
            if (current_inside && !append_vertex(b,&next_count,current)) return false;
        }
        count=next_count;
        for (size_t i=0;i<count;i++) a[i]=b[i];
    }
    /* Commit output atomically: no partial polygon escapes on failure. */
    for (size_t i=0;i<count;i++) output->vertices[i]=a[i];
    output->count=count;
    return true;
}
