#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGeMeasured", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* Behaviour PPSSPP measured on a PSP (its gpu/probe experiments) that differs from
   what an API reading suggests. */
#define STRIDE 512u
#define BACK 0x00000000u

typedef struct {
  float u, v;
  float x, y, z;
} TexVertex;

typedef struct {
  float nx, ny, nz;
  float x, y, z;
} LitVertex;

static uint32_t failed;
static uint32_t texels[32 * 32] __attribute__((aligned(64)));
static uint32_t palette[32] __attribute__((aligned(64)));
static uint8_t indices[8 * 8] __attribute__((aligned(64)));

static const float identity[16] = {
  1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
  0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
};

static uint32_t read_pixel(uint32_t x, uint32_t y)
{
  return ((volatile uint32_t *)(0xa0000000u |
      (uint32_t)(uintptr_t)sceGeEdramGetAddr()))[y * STRIDE + x] & 0x00ffffffu;
}

static void expect(const char *name, uint32_t x, uint32_t y, uint32_t want)
{
  uint32_t got = read_pixel(x, y);
  if (got != want)
    failed++;
  printf("measured %s (%u,%u) got=%06x want=%06x %s\n", name, (unsigned)x,
         (unsigned)y, (unsigned)got, (unsigned)want, got == want ? "ok" : "BAD");
}

static void expect_red(const char *name, uint32_t x, uint32_t y, uint32_t low,
                       uint32_t high)
{
  uint32_t got = read_pixel(x, y) & 0xffu;
  if (got < low || got > high)
    failed++;
  printf("measured %s (%u,%u) red=%u want=%u..%u %s\n", name, (unsigned)x,
         (unsigned)y, (unsigned)got, (unsigned)low, (unsigned)high,
         got >= low && got <= high ? "ok" : "BAD");
}

static void texel_sprite(float x0, float y0, float u0, float v0, float x1, float y1,
                         float u1, float v1)
{
  TexVertex *v = sceGuGetMemory(2u * sizeof(*v));
  v[0] = (TexVertex){u0, v0, x0, y0, 0.0f};
  v[1] = (TexVertex){u1, v1, x1, y1, 0.0f};
  sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 2, NULL, v);
}

static void flat(float x, float y, uint32_t color)
{
  VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
  v[0] = (VitaMipsGeVertexBasic2D){color, x, y, 0.0f};
  v[1] = (VitaMipsGeVertexBasic2D){color, x + 16.0f, y + 16.0f, 0.0f};
  sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 2, NULL, v);
}

/* A quad at view z, under the identity projection. */
static void plain_quad(float x, float y, float z, float unused)
{
  VitaMipsGeVertexBasic2D *v = sceGuGetMemory(6u * sizeof(*v));
  float x0 = (x - 240.0f) / 240.0f;
  float y0 = (136.0f - y) / 136.0f;
  float x1 = (x + 16.0f - 240.0f) / 240.0f;
  float y1 = (136.0f - y - 16.0f) / 136.0f;
  (void)unused;
  v[0] = (VitaMipsGeVertexBasic2D){0xff0000ffu, x0, y0, z};
  v[1] = (VitaMipsGeVertexBasic2D){0xff0000ffu, x0, y1, z};
  v[2] = (VitaMipsGeVertexBasic2D){0xff0000ffu, x1, y0, z};
  v[3] = (VitaMipsGeVertexBasic2D){0xff0000ffu, x1, y0, z};
  v[4] = (VitaMipsGeVertexBasic2D){0xff0000ffu, x0, y1, z};
  v[5] = (VitaMipsGeVertexBasic2D){0xff0000ffu, x1, y1, z};
  sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                 6, NULL, v);
}

/* 64 pixels wide, z 0 at the left and -1.5 at the right, so it crosses z/w = -1 two
   thirds of the way along. */
static void near_crossing(float x, float y, float far_z, uint32_t color)
{
  VitaMipsGeVertexBasic2D *v = sceGuGetMemory(6u * sizeof(*v));
  float x0 = (x - 240.0f) / 240.0f;
  float y0 = (136.0f - y) / 136.0f;
  float x1 = (x + 64.0f - 240.0f) / 240.0f;
  float y1 = (136.0f - y - 16.0f) / 136.0f;
  v[0] = (VitaMipsGeVertexBasic2D){color, x0, y0, 0.0f};
  v[1] = (VitaMipsGeVertexBasic2D){color, x0, y1, 0.0f};
  v[2] = (VitaMipsGeVertexBasic2D){color, x1, y0, far_z};
  v[3] = (VitaMipsGeVertexBasic2D){color, x1, y0, far_z};
  v[4] = (VitaMipsGeVertexBasic2D){color, x0, y1, 0.0f};
  v[5] = (VitaMipsGeVertexBasic2D){color, x1, y1, far_z};
  sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                 6, NULL, v);
}

/* A quad over the screen rectangle, in the clip space of an identity projection. */
static void lit_quad(float x, float y, float nx, float ny, float nz)
{
  LitVertex *v = sceGuGetMemory(6u * sizeof(*v));
  float x0 = (x - 240.0f) / 240.0f;
  float y0 = (136.0f - y) / 136.0f;
  float x1 = (x + 16.0f - 240.0f) / 240.0f;
  float y1 = (136.0f - y - 16.0f) / 136.0f;
  v[0] = (LitVertex){nx, ny, nz, x0, y0, 0.0f};
  v[1] = (LitVertex){nx, ny, nz, x0, y1, 0.0f};
  v[2] = (LitVertex){nx, ny, nz, x1, y0, 0.0f};
  v[3] = (LitVertex){nx, ny, nz, x1, y0, 0.0f};
  v[4] = (LitVertex){nx, ny, nz, x0, y1, 0.0f};
  v[5] = (LitVertex){nx, ny, nz, x1, y1, 0.0f};
  sceGuDrawArray(GU_TRIANGLES, GU_NORMAL_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                 6, NULL, v);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  uint32_t x;
  uint32_t y;
  int sync;

  printf("VitaMips GE measured behaviour\n");
  if (sceGuInit() < 0) {
    sceKernelExitGame();
    return 1;
  }
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE, PSP_DISPLAY_PIXEL_FORMAT_8888,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  for (y = 0u; y < 32u; y++)
    for (x = 0u; x < 32u; x++)
      texels[y * 32u + x] = 0xff000000u | (y << 11) | (x << 3);
  for (x = 0u; x < 32u; x++)
    palette[x] = x < 16u ? 0xff0000ffu : 0xff00ff00u;
  sceKernelDcacheWritebackRange(texels, sizeof(texels));
  sceKernelDcacheWritebackRange(palette, sizeof(palette));
  sceKernelDcacheWritebackRange(indices, sizeof(indices));

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, STRIDE);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuDepthRange(65535, 0);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuShadeModel(GU_SMOOTH);
  sceGuClearColor(BACK);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  sceGuTexMode(GU_PSM_8888, 0, 0, GU_FALSE);
  sceGuTexImage(0, 32, 32, 32, texels);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuEnable(GU_TEXTURE_2D);

  /* Bottom left to top right turns the texture: exp121-122. */
  texel_sprite(10.0f, 26.0f, 0.0f, 16.0f, 26.0f, 10.0f, 16.0f, 0.0f);
  /* Top left to bottom right does not. */
  texel_sprite(40.0f, 10.0f, 0.0f, 0.0f, 56.0f, 26.0f, 16.0f, 16.0f);
  /* Colour doubling applies to REPLACE too: exp86. */
  sceGuSendCommandi(0xc9, (1 << 16) | GU_TFX_REPLACE);
  texel_sprite(70.0f, 10.0f, 4.0f, 4.0f, 86.0f, 26.0f, 5.0f, 5.0f);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
  sceGuDisable(GU_TEXTURE_2D);

  sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)identity);
  sceGuEnable(GU_LIGHTING);
  sceGuEnable(GU_LIGHT0);
  sceGuAmbient(0xff000000u);
  sceGuModelColor(0u, 0u, 0xffffffffu, 0xffffffffu);
  sceGuColorMaterial(0);
  sceGuLightMode(0);
  {
    ScePspFVector3 toward = {0.0f, 0.0f, 1.0f};
    sceGuLight(0, GU_DIRECTIONAL, GU_DIFFUSE_AND_SPECULAR, &toward);
  }
  sceGuLightColor(0, GU_AMBIENT, 0u);
  sceGuLightColor(0, GU_DIFFUSE, 0u);
  sceGuLightColor(0, GU_SPECULAR, 0xffffffffu);

  /* The GE's pow is piecewise linear: N.H 0.9 to the 16th is 0.1125, not 0.185. */
  sceGuSpecular(16.0f);
  lit_quad(10.0f, 40.0f, 0.43589f, 0.0f, 0.9f);
  sceGuSpecular(1.0f);
  /* The viewer is the view matrix's third column, not (0,0,1): gpu/lighting/specular. */
  lit_quad(40.0f, 40.0f, 0.0f, 0.0f, 1.0f);
  {
    static const float view[16] = {
      1.0f, 0.0f, 0.70711f, 0.0f,
      0.0f, 1.0f, 0.0f, 0.0f,
      0.0f, 0.0f, 0.70711f, 0.0f,
      0.0f, 0.0f, 0.0f, 1.0f
    };
    sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)view);
  }
  lit_quad(70.0f, 40.0f, 0.0f, 0.0f, 1.0f);
  sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)identity);
  /* A zero normal gets no diffuse or specular from any light: exp173. */
  sceGuLightColor(0, GU_DIFFUSE, 0xffffffffu);
  lit_quad(100.0f, 40.0f, 0.0f, 0.0f, 0.0f);
  lit_quad(130.0f, 40.0f, 0.0f, 0.0f, 1.0f);
  sceGuDisable(GU_LIGHTING);

  /* The GE does not clip rectangles: a vertex behind the camera drops the whole
     one, as gpu/clipping/guardband shows. */
  {
    VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (VitaMipsGeVertexBasic2D){0xff00ff00u, -0.5f, 0.0f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){0xff00ff00u, -0.4f, -0.1f, 0.0f};
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                   2, NULL, v);
  }
  {
    static const float behind[16] = {
      1.0f, 0.0f, 0.0f, 0.0f,
      0.0f, 1.0f, 0.0f, 0.0f,
      0.0f, 0.0f, 1.0f, -1.0f,
      0.0f, 0.0f, 0.0f, 0.5f
    };
    VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
    sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)behind);
    /* w = 0.5 - z, so the far corner of this one has w below zero. */
    v[0] = (VitaMipsGeVertexBasic2D){0xff0000ffu, 0.0f, 0.0f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){0xff0000ffu, 0.2f, -0.2f, 1.0f};
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                   2, NULL, v);
    sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)identity);
  }
  sceGuFinish();
  sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

  /* (12,14): turned, u = 26-y and v = 26-x give texel (11,13). */
  expect("sprite-turned", 12, 14, (13u << 11) | (11u << 3));
  /* Plain: u = x-40 and v = y-10. */
  expect("sprite-plain", 44, 14, (4u << 11) | (4u << 3));
  expect("replace-doubled", 78, 18, (8u << 11) | (8u << 3));
  expect_red("pow-piecewise", 18, 48, 26u, 31u);
  expect_red("viewer-default", 48, 48, 253u, 255u);
  expect_red("viewer-from-view", 78, 48, 232u, 239u);
  expect_red("zero-normal", 108, 48, 0u, 0u);
  expect_red("normal-lit", 138, 48, 253u, 255u);
  /* Screen x = 240 + 240*-0.45 = 132, y = 136. */
  expect("rectangle-in-range", 132, 142, 0x00ff00u);
  /* Would land around x = 240..336 if it were clipped and drawn. */
  expect("rectangle-behind-dropped", 250, 130, BACK);

  /* Fragment and texture behaviour, second list. */
  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, STRIDE);
  /* A draw sees earlier draws of its target, across the tile-based scene. */
  flat(310.0f, 10.0f, 0xff0000ffu);
  sceGuEnable(GU_TEXTURE_2D);
  sceGuTexImage(0, 512, 256, STRIDE, sceGeEdramGetAddr());
  texel_sprite(340.0f, 10.0f, 310.0f, 10.0f, 356.0f, 26.0f, 326.0f, 26.0f);
  sceGuDisable(GU_TEXTURE_2D);
  /* Fixed blends truncate each term: 200*100 twice is 156, not 157. d0baab56. */
  flat(190.0f, 10.0f, 0xff0000c8u);
  sceGuEnable(GU_BLEND);
  sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0x646464u, 0x646464u);
  flat(190.0f, 10.0f, 0xff0000c8u);
  sceGuDisable(GU_BLEND);
  /* Fog comes before the colour test: a fully fogged draw is tested as fog colour. */
  sceGuColor(0xff0000ffu);
  sceGuFog(-2.0f, -1.0f, 0x00ff00u);
  sceGuEnable(GU_FOG);
  sceGuEnable(GU_COLOR_TEST);
  sceGuColorFunc(GU_EQUAL, 0x00ff00u, 0xffffffu);
  plain_quad(220.0f, 10.0f, 0.0f, 0.0f);
  sceGuDisable(GU_COLOR_TEST);
  sceGuDisable(GU_FOG);
  /* The GE does not divide by q <= 0: it samples the last texel. gpu/texmtx/negq. */
  {
    static const float negative_q[16] = {
      1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
      0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, -1.0f, 1.0f
    };
    TexVertex *v = sceGuGetMemory(6u * sizeof(*v));
    float x0 = (250.0f - 240.0f) / 240.0f;
    float y0 = (136.0f - 10.0f) / 136.0f;
    float x1 = (266.0f - 240.0f) / 240.0f;
    float y1 = (136.0f - 26.0f) / 136.0f;
    v[0] = (TexVertex){0.25f, 0.25f, x0, y0, 0.0f};
    v[1] = (TexVertex){0.25f, 0.25f, x0, y1, 0.0f};
    v[2] = (TexVertex){0.25f, 0.25f, x1, y0, 0.0f};
    v[3] = (TexVertex){0.25f, 0.25f, x1, y0, 0.0f};
    v[4] = (TexVertex){0.25f, 0.25f, x0, y1, 0.0f};
    v[5] = (TexVertex){0.25f, 0.25f, x1, y1, 0.0f};
    sceGuSetMatrix(GU_TEXTURE, (const ScePspFMatrix4 *)negative_q);
    sceGuTexMode(GU_PSM_8888, 0, 0, GU_FALSE);
    sceGuTexImage(0, 32, 32, 32, texels);
    sceGuTexProjMapMode(GU_UV);
    sceGuTexMapMode(GU_TEXTURE_MATRIX, 0, 0);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF |
                   GU_TRANSFORM_3D, 6, NULL, v);
    sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0);
  }
  /* The separate-CLUT bit: mip level n adds n * 16 to a CLUT4 index. exp90. */
  sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
  sceGuClutLoad(4, palette);
  sceGuTexMode(GU_PSM_T4, 1, 1, GU_FALSE);
  sceGuTexImage(0, 8, 8, 8, indices);
  sceGuTexImage(1, 4, 4, 4, indices);
  sceGuTexLevelMode(GU_TEXTURE_CONST, 1.0f);
  sceGuTexFilter(GU_NEAREST_MIPMAP_NEAREST, GU_NEAREST);
  texel_sprite(280.0f, 10.0f, 0.0f, 0.0f, 296.0f, 26.0f, 4.0f, 4.0f);
  sceGuTexLevelMode(GU_TEXTURE_AUTO, 0.0f);
  sceGuTexMode(GU_PSM_8888, 0, 0, GU_FALSE);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuDisable(GU_TEXTURE_2D);
  /* A 45 degree line lights one pixel per column. */
  {
    VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (VitaMipsGeVertexBasic2D){0xffffffffu, 200.0f, 80.0f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){0xffffffffu, 240.0f, 120.0f, 0.0f};
    sceGuDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2,
                   NULL, v);
  }
  /* The near plane clips with the flag on. Off, nothing is clipped and a triangle with a
     vertex outside the depth range goes whole, as Sony's path does under Adrenaline. */
  sceGuEnable(GU_CLIP_PLANES);
  near_crossing(300.0f, 80.0f, -1.5f, 0xff00ff00u);
  sceGuDisable(GU_CLIP_PLANES);
  near_crossing(300.0f, 110.0f, -1.5f, 0xff00ffffu);
  near_crossing(300.0f, 140.0f, -1.0f, 0xff00ffffu);
  sceGuEnable(GU_CLIP_PLANES);
  /* The pixel mask applies to clears: keep everything but red. */
  flat(370.0f, 10.0f, 0xff404040u);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuScissor(370, 10, 386, 26);
  sceGuPixelMask(0x00ffff00u);
  sceGuClearColor(0xffffffffu);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  sceGuPixelMask(0u);
  sceGuScissor(0, 0, 480, 272);
  sceGuFinish();
  sync |= sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

  expect_red("fixed-blend-truncates", 198, 18, 156u, 156u);
  expect("fog-before-color-test", 228, 18, 0x00ff00u);
  expect("q-negative-last-texel", 258, 18, (31u << 11) | (31u << 3));
  expect("mip-clut-separate", 288, 18, 0x00ff00u);
  expect("self-texture-source", 318, 18, 0x0000ffu);
  expect("self-texture-sees-draw", 348, 18, 0x0000ffu);
  {
    uint32_t row;
    uint32_t lit = 0u;
    for (row = 90u; row < 130u; row++)
      if (read_pixel(220u, row) == 0xffffffu)
        lit++;
    if (lit != 1u)
      failed++;
    printf("measured line-one-per-column lit=%u %s\n", (unsigned)lit,
           lit == 1u ? "ok" : "BAD");
  }
  expect("near-clip-front", 305, 88, 0x00ff00u);
  expect("near-clip-past-plane", 345, 88, BACK);
  expect("no-clip-past-range", 305, 118, BACK);
  expect("no-clip-past-plane", 345, 118, BACK);
  expect("no-clip-edge-of-range", 345, 148, 0x00ffffu);
  expect("clear-masked", 378, 18, 0x4040ffu);

  printf("ge-measured failed=%u sync=%d %s\n", (unsigned)failed, sync,
         failed == 0u && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
