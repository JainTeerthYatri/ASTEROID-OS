#include <asteroid/graphics_scene.h>
#include <asteroid/graphics_math.h>
#include <asteroid/graphics_pipeline.h>
#include <asteroid/graphics_rasterizer.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#define SW 320U
#define SH 200U
#define PIXELS (SW*SH)
static uint32_t colors[PIXELS], depths[PIXELS];
static bool ratio(int64_t n,int64_t d,int32_t *o){if(!o||d<=0)return false;int64_t v=n/d;if(v<INT32_MIN||v>INT32_MAX)return false;*o=(int32_t)v;return true;}
static bool screen_vertex(const asteroid_gfx_vec4_t *p,asteroid_gfx_screen_vertex_t *s){int32_t x,y,z;if(!p||!s||p->w<=0||!ratio((int64_t)p->x*65536,p->w,&x)||!ratio((int64_t)p->y*65536,p->w,&y)||!ratio((int64_t)p->z*65536,p->w,&z))return false;int64_t sx=((int64_t)x+65536)*(SW-1)/(2LL*65536),sy=((int64_t)65536-y)*(SH-1)/(2LL*65536),d=((int64_t)z+65536)/2;if(sx<INT32_MIN||sx>INT32_MAX||sy<INT32_MIN||sy>INT32_MAX||d<0||d>65536)return false;s->x=(int32_t)sx;s->y=(int32_t)sy;s->depth=(int32_t)d;return true;}
static bool draw(asteroid_gfx_raster_target_t *t,const asteroid_gfx_mat4_t *vp,const asteroid_gfx_vec3_t v[3],uint32_t c){asteroid_gfx_vec4_t in[3];asteroid_gfx_clip_polygon_t poly;for(size_t i=0;i<3;i++){asteroid_gfx_vec4_t p={v[i].x,v[i].y,v[i].z,65536};if(!asteroid_gfx_mat4_transform_vec4(vp,&p,&in[i]))return false;}if(!asteroid_gfx_clip_triangle(in,&poly))return false;for(size_t i=1;i+1<poly.count;i++){asteroid_gfx_screen_vertex_t tri[3];if(!screen_vertex(&poly.vertices[0],&tri[0])||!screen_vertex(&poly.vertices[i],&tri[1])||!screen_vertex(&poly.vertices[i+1],&tri[2])||!asteroid_gfx_rasterize_triangle(t,tri,c))return false;}return true;}
bool asteroid_gfx_scene_render(asteroid_framebuffer_t *fb){const asteroid_gfx_camera_t cam={{0,0,0},{65536,0,0},{0,65536,0},{0,0,-65536}};const asteroid_gfx_vec3_t f[4][3]={{{-65536,-65536,-196608},{65536,-65536,-196608},{0,65536,-196608}},{{-65536,-65536,-196608},{0,0,-131072},{0,65536,-196608}},{{65536,-65536,-196608},{0,65536,-196608},{0,0,-131072}},{{-65536,-65536,-196608},{65536,-65536,-196608},{0,0,-131072}}};static const uint32_t fc[4]={0x18A0D8,0x24C58A,0xE0A43A,0x7658D8};asteroid_gfx_mat4_t view,proj,vp;asteroid_gfx_raster_target_t target={colors,depths,SW,SH,SW};if(!fb||!fb->initialized||!fb->address||!fb->width||!fb->height||fb->width>32768||fb->height>32768||!asteroid_gfx_camera_build_view(&cam,&view)||!asteroid_gfx_perspective_build(65536,65536,16384,20*65536,&proj)||!asteroid_gfx_mat4_multiply(&proj,&view,&vp))return false;for(size_t i=0;i<PIXELS;i++){colors[i]=0x000C1220;depths[i]=ASTEROID_GFX_DEPTH_CLEAR;}for(size_t i=0;i<4;i++)if(!draw(&target,&vp,f[i],fc[i]))return false;if(!asteroid_framebuffer_clear(fb,8,12,22))return false;for(uint64_t y=0;y<fb->height;y++){uint32_t sy=(uint32_t)(y*SH/fb->height);for(uint64_t x=0;x<fb->width;x++){uint32_t sx=(uint32_t)(x*SW/fb->width),p=colors[(size_t)sy*SW+sx];if(!asteroid_framebuffer_put_pixel(fb,x,y,(uint8_t)(p>>16),(uint8_t)(p>>8),(uint8_t)p))return false;}}return true;}
