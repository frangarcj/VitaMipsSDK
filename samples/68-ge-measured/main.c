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
  sceKernelDcacheWritebackRange(texels, sizeof(texels));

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

  printf("ge-measured failed=%u sync=%d %s\n", (unsigned)failed, sync,
         failed == 0u && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
