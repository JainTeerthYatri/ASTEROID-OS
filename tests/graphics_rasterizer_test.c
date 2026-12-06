#include <asteroid/graphics_rasterizer.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "graphics rasterizer test failed at line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void) {
    uint32_t color[8 * 8];
    uint32_t depth[8 * 8];
    asteroid_gfx_raster_target_t target = {color, depth, 8, 8, 8};
    asteroid_gfx_screen_vertex_t near_tri[3] = {
        {1, 1, 16384}, {6, 1, 16384}, {1, 6, 16384}
    };
    asteroid_gfx_screen_vertex_t far_tri[3] = {
        {1, 1, 49152}, {6, 1, 49152}, {1, 6, 49152}
    };
    memset(color, 0, sizeof(color));
    for (size_t i = 0; i < 64; ++i) depth[i] = ASTEROID_GFX_DEPTH_CLEAR;

    CHECK(asteroid_gfx_rasterize_triangle(&target, near_tri, 0x00112233u));
    CHECK(color[1 * 8 + 1] == 0x00112233u);
    CHECK(color[2 * 8 + 2] == 0x00112233u);
    CHECK(color[7 * 8 + 7] == 0);
    CHECK(depth[1 * 8 + 1] == 16384u);

    CHECK(asteroid_gfx_rasterize_triangle(&target, far_tri, 0x00ABCDEFu));
    CHECK(color[1 * 8 + 1] == 0x00112233u);
    CHECK(depth[1 * 8 + 1] == 16384u);

    /* Reverse winding must produce the same covered pixels. */
    asteroid_gfx_screen_vertex_t reversed[3] = {
        near_tri[0], near_tri[2], near_tri[1]
    };
    CHECK(asteroid_gfx_rasterize_triangle(&target, reversed, 0x00445566u));
    CHECK(color[1 * 8 + 1] == 0x00112233u);

    asteroid_gfx_screen_vertex_t degenerate[3] = {
        {0, 0, 0}, {1, 1, 0}, {2, 2, 0}
    };
    CHECK(asteroid_gfx_rasterize_triangle(&target, degenerate, 0x00FFFFFFu));
    asteroid_gfx_screen_vertex_t invalid[3] = {
        {0, 0, 0}, {1, 1, 0}, {2, 2, 70000}
    };
    CHECK(!asteroid_gfx_rasterize_triangle(&target, invalid, 0));
    CHECK(!asteroid_gfx_rasterize_triangle(NULL, near_tri, 0));
    target.stride = 7;
    CHECK(!asteroid_gfx_rasterize_triangle(&target, near_tri, 0));
    puts("GRAPHICS_RASTERIZER_TEST_OK");
    return 0;
}
