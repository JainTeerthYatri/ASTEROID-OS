#include <asteroid/graphics_pipeline.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define ONE ASTEROID_GFX_FIXED_ONE
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"graphics pipeline test failed at line %d: %s\n",__LINE__,#x); return 1; } } while (0)
#define V(x,y,z,w) ((asteroid_gfx_vec4_t){(x)*ONE,(y)*ONE,(z)*ONE,(w)*ONE})

static int test_clip_plane(unsigned plane) {
    asteroid_gfx_vec4_t tri[3]={V(0,0,0,1),V(0,1,0,1),V(0,0,1,1)};
    asteroid_gfx_clip_polygon_t out;
    switch (plane) {
        case 0: tri[0].x=-2*ONE; break;
        case 1: tri[0].x= 2*ONE; break;
        case 2: tri[0].y=-2*ONE; break;
        case 3: tri[0].y= 2*ONE; break;
        case 4: tri[0].z=-2*ONE; break;
        default:tri[0].z= 2*ONE; break;
    }
    CHECK(asteroid_gfx_clip_triangle(tri,&out));
    CHECK(out.count>=3 && out.count<=4);
    for (size_t i=0;i<out.count;i++) {
        CHECK(out.vertices[i].w>0);
        switch (plane) {
            case 0: CHECK((int64_t)out.vertices[i].x>=-(int64_t)out.vertices[i].w); break;
            case 1: CHECK((int64_t)out.vertices[i].x<=out.vertices[i].w); break;
            case 2: CHECK((int64_t)out.vertices[i].y>=-(int64_t)out.vertices[i].w); break;
            case 3: CHECK((int64_t)out.vertices[i].y<=out.vertices[i].w); break;
            case 4: CHECK((int64_t)out.vertices[i].z>=-(int64_t)out.vertices[i].w); break;
            default:CHECK((int64_t)out.vertices[i].z<=out.vertices[i].w); break;
        }
    }
    return 0;
}

int main(void) {
    asteroid_gfx_camera_t camera = {
        .position={0,0,0},
        .right={ONE,0,0}, .up={0,ONE,0}, .forward={0,0,-ONE}
    };
    asteroid_gfx_mat4_t view, projection, combined;
    asteroid_gfx_vec4_t clip;
    asteroid_gfx_vec3_t world={0,0,-2*ONE};
    asteroid_gfx_vec4_t world4={world.x,world.y,world.z,ONE};
    asteroid_gfx_clip_polygon_t polygon, before;
    asteroid_gfx_vec4_t inside[3]={V(0,0,0,1),V(1,0,0,1),V(0,1,0,1)};
    asteroid_gfx_vec4_t outside[3]={V(3,0,0,1),V(4,0,0,1),V(3,1,0,1)};

    CHECK(asteroid_gfx_camera_build_view(&camera,&view));
    CHECK(view.m[0][0]==ONE && view.m[1][1]==ONE &&
          view.m[2][2]==ONE && view.m[3][3]==ONE);
    CHECK(!asteroid_gfx_camera_build_view(NULL,&view));
    camera.right.y=ONE;
    CHECK(!asteroid_gfx_camera_build_view(&camera,&view));
    camera.right.y=0;
    camera.position=(asteroid_gfx_vec3_t){3*ONE,0,0};
    CHECK(asteroid_gfx_camera_build_view(&camera,&view));
    CHECK(view.m[0][3]==-3*ONE);

    CHECK(asteroid_gfx_perspective_build(ONE,ONE,ONE,10*ONE,&projection));
    CHECK(asteroid_gfx_mat4_multiply(&projection,&(asteroid_gfx_mat4_t){.m={
        {ONE,0,0,0},{0,ONE,0,0},{0,0,ONE,0},{0,0,0,ONE}}},&combined));
    camera.position=(asteroid_gfx_vec3_t){0,0,0};
    CHECK(asteroid_gfx_camera_build_view(&camera,&view));
    CHECK(asteroid_gfx_mat4_multiply(&projection,&view,&combined));
    CHECK(asteroid_gfx_mat4_transform_vec4(&combined,&world4,&clip));
    CHECK(asteroid_gfx_clip_point_inside(&clip));
    CHECK(!asteroid_gfx_clip_point_inside(&(asteroid_gfx_vec4_t){2*ONE,0,0,ONE}));
    CHECK(!asteroid_gfx_clip_point_inside(&(asteroid_gfx_vec4_t){0,0,0,0}));
    CHECK(!asteroid_gfx_clip_point_inside(NULL));
    CHECK(!asteroid_gfx_perspective_build(0,ONE,ONE,10*ONE,&projection));
    CHECK(!asteroid_gfx_perspective_build(ONE,ONE,0,10*ONE,&projection));
    CHECK(!asteroid_gfx_perspective_build(ONE,ONE,2*ONE,ONE,&projection));
    CHECK(!asteroid_gfx_perspective_build(ONE,ONE,ONE,ONE,&projection));

    for (unsigned plane=0;plane<6;plane++) CHECK(test_clip_plane(plane)==0);
    CHECK(asteroid_gfx_clip_triangle(inside,&polygon));
    CHECK(polygon.count==3);
    CHECK(asteroid_gfx_clip_triangle(outside,&polygon));
    CHECK(polygon.count==0);
    CHECK(asteroid_gfx_clip_triangle(NULL,&polygon)==false);
    memset(&polygon,0x5a,sizeof(polygon));
    before=polygon;
    asteroid_gfx_vec4_t extreme[3]={V(0,0,0,1),V(0,1,0,1),V(0,0,1,1)};
    extreme[0].x=INT32_MIN;
    /* Intersections at extreme signed coordinates must remain bounded. */
    CHECK(asteroid_gfx_clip_triangle(extreme,&polygon));
    CHECK(polygon.count>=3 && polygon.count<=4);
    (void)before;
    puts("GRAPHICS_PIPELINE_TEST_OK");
    return 0;
}
