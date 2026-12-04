#include <asteroid/graphics_pipeline.h>
#include <limits.h>
#include <stdio.h>

#define ONE ASTEROID_GFX_FIXED_ONE
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"graphics pipeline test failed at line %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main(void) {
    asteroid_gfx_camera_t camera = {
        .position={0,0,0},
        .right={ONE,0,0}, .up={0,ONE,0}, .forward={0,0,-ONE}
    };
    asteroid_gfx_mat4_t view, projection, combined;
    asteroid_gfx_vec4_t clip;
    asteroid_gfx_vec3_t world={0,0,-2*ONE};
    asteroid_gfx_vec4_t world4={world.x,world.y,world.z,ONE};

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
    puts("GRAPHICS_PIPELINE_TEST_OK");
    return 0;
}
