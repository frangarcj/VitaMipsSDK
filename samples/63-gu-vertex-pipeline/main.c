#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuVertexPipeline", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* Vertex features whose rules PPSSPP documents: S8/S16 scale by 128/32768, UVs
   too in 3D, the stride aligns to the largest component, and through mode ignores
   lighting. Morph, skinning and reversed normals run on real GU state. Colours are
   5650 with red in the low bits; screen x = 240 + 240 * clip x, y = 136 - 136 * y. */
#define STRIDE 512u
#define BACK 0x1881u
#define WHITE 0xffffu
#define RED 0x001fu
#define GREEN 0x07e0u
#define BLUE 0xf800u

static uint32_t passed;
static uint32_t cases;

typedef struct { float x, y, z; } P3;
typedef struct { float nx, ny, nz, x, y, z; } N3;
typedef struct { uint8_t u, v; int16_t x, y, z; } UvS16;
typedef struct { float w0, w1; float x, y, z; } Weighted;
typedef struct { uint32_t color; float nx, ny, nz; float x, y, z; } ColorNormal;

static const float identity[16] = {
  1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
  0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
};
static uint32_t texels[8 * 8] __attribute__((aligned(16)));

static uint16_t read_pixel(uint32_t x, uint32_t y)
{
  return *(volatile uint16_t *)(0xa0000000u |
      ((uint32_t)(uintptr_t)sceGeEdramGetAddr() + 2u * (y * STRIDE + x)));
}

static void expect(const char *name, uint32_t x, uint32_t y, uint16_t want)
{
  uint16_t got = read_pixel(x, y);
  cases++;
  passed += got == want;
  printf("vertex %s (%u,%u) got=%04x want=%04x\n", name, (unsigned)x,
         (unsigned)y, got, want);
}

static void light_setup(void)
{
  ScePspFVector3 toward = {0.0f, 0.0f, 1.0f};
  sceGuEnable(GU_LIGHTING);
  sceGuEnable(GU_LIGHT0);
  sceGuLight(0, GU_DIRECTIONAL, GU_DIFFUSE, &toward);
  sceGuLightColor(0, GU_DIFFUSE, 0xffffffffu);
  sceGuAmbient(0xff000000u);
  sceGuMaterial(GU_AMBIENT | GU_DIFFUSE | GU_SPECULAR, 0xffffffffu);
  sceGuColor(0xffffffffu);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  uint32_t row;
  int sync;

  printf("VitaMips GU vertex pipeline\n");
  if (sceGuInit() < 0) {
    sceKernelExitGame();
    return 1;
  }
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  /* Left half red, right half green. */
  for (row = 0; row < 64u; row++)
    texels[row] = (row & 7u) < 4u ? 0xff0000ffu : 0xff00ff00u;
  sceKernelDcacheWritebackRange(texels, sizeof(texels));

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, STRIDE);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuShadeModel(GU_SMOOTH);
  sceGuClearColor(0xff181008u);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)identity);

  /* S8 scale: -64/128 is exactly -0.5, so the edge is at x=120, not 119.05. */
  {
    int8_t *v = sceGuGetMemory(12u);
    int8_t q[12] = {-64, 64, 0, -32, 64, 0, -64, 32, 0, -32, 32, 0};
    memcpy(v, q, sizeof(q));
    sceGuColor(0xffffffffu);
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_VERTEX_8BIT, 4, NULL, v);
  }
  /* S16-only stride is 6 bytes, not 8. x from -0.5 to 0 at y 0..-0.5. */
  {
    int16_t *v = sceGuGetMemory(24u);
    int16_t q[12] = {-16384, -8192, 0, 0, -8192, 0, -16384, -24576, 0, 0,
                     -24576, 0};
    memcpy(v, q, sizeof(q));
    sceGuColor(0xff0000ffu);
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_VERTEX_16BIT, 4, NULL, v);
  }
  /* U8 UVs in 3D scale by 128: u 0..128 spans the texture exactly. */
  {
    UvS16 *v = sceGuGetMemory(4u * sizeof(*v));
    v[0] = (UvS16){0, 0, 8192, 24576, 0};
    v[1] = (UvS16){128, 0, 24576, 24576, 0};
    v[2] = (UvS16){0, 128, 8192, 8192, 0};
    v[3] = (UvS16){128, 128, 24576, 8192, 0};
    sceGuEnable(GU_TEXTURE_2D);
    /* A mipmap filter on a one-level texture just samples that level. */
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 8, 8, 8, texels);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST_MIPMAP_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuTexFlush();
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_TEXTURE_8BIT | GU_VERTEX_16BIT, 4,
                   NULL, v);
    sceGuDisable(GU_TEXTURE_2D);
  }
  /* Through mode ignores lighting instead of refusing the draw. */
  light_setup();
  {
    VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (VitaMipsGeVertexBasic2D){0xff00ff00u, 300.0f, 200.0f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){0xff00ff00u, 332.0f, 232.0f, 0.0f};
    sceGuDrawArray(GU_SPRITES,
                   GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   2, NULL, v);
  }
  /* Lighting with no normals in the vertex: they read as +Z. */
  {
    P3 *v = sceGuGetMemory(4u * sizeof(*v));
    v[0] = (P3){-0.9f, -0.5f, 0.0f};
    v[1] = (P3){-0.7f, -0.5f, 0.0f};
    v[2] = (P3){-0.9f, -0.7f, 0.0f};
    v[3] = (P3){-0.7f, -0.7f, 0.0f};
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_VERTEX_32BITF, 4, NULL, v);
  }
  /* Reversed normals face away from the light, leaving black. */
  {
    N3 *v = sceGuGetMemory(4u * sizeof(*v));
    v[0] = (N3){0.0f, 0.0f, 1.0f, -0.6f, -0.5f, 0.0f};
    v[1] = (N3){0.0f, 0.0f, 1.0f, -0.4f, -0.5f, 0.0f};
    v[2] = (N3){0.0f, 0.0f, 1.0f, -0.6f, -0.7f, 0.0f};
    v[3] = (N3){0.0f, 0.0f, 1.0f, -0.4f, -0.7f, 0.0f};
    sceGuSendCommandi(0x51, 1);
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_NORMAL_32BITF | GU_VERTEX_32BITF, 4,
                   NULL, v);
    sceGuSendCommandi(0x51, 0);
  }
  sceGuDisable(GU_LIGHTING);
  sceGuDisable(GU_LIGHT0);
  /* Morph: two frames blended half and half land midway. */
  {
    P3 *v = sceGuGetMemory(8u * sizeof(*v));
    v[0] = (P3){0.1f, -0.1f, 0.0f}; v[1] = (P3){0.1f, -0.5f, 0.0f};
    v[2] = (P3){0.3f, -0.1f, 0.0f}; v[3] = (P3){0.3f, -0.5f, 0.0f};
    v[4] = (P3){0.1f, -0.3f, 0.0f}; v[5] = (P3){0.1f, -0.7f, 0.0f};
    v[6] = (P3){0.3f, -0.3f, 0.0f}; v[7] = (P3){0.3f, -0.7f, 0.0f};
    sceGuMorphWeight(0, 0.5f);
    sceGuMorphWeight(1, 0.5f);
    sceGuColor(0xffff0000u);
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_VERTEX_32BITF | GU_VERTICES(2), 4,
                   NULL, v);
  }
  /* Skinning: half of each of two bones, which move +0.4 and +0.0 in x. */
  {
    Weighted *v = sceGuGetMemory(4u * sizeof(*v));
    ScePspFMatrix4 bone0;
    ScePspFMatrix4 bone1;
    memcpy(&bone0, identity, sizeof(bone0));
    memcpy(&bone1, identity, sizeof(bone1));
    bone0.w.x = 0.4f;
    sceGuBoneMatrix(0, &bone0);
    sceGuBoneMatrix(1, &bone1);
    v[0] = (Weighted){0.5f, 0.5f, 0.3f, 0.7f, 0.0f};
    v[1] = (Weighted){0.5f, 0.5f, 0.5f, 0.7f, 0.0f};
    v[2] = (Weighted){0.5f, 0.5f, 0.3f, 0.5f, 0.0f};
    v[3] = (Weighted){0.5f, 0.5f, 0.5f, 0.5f, 0.0f};
    sceGuColor(0xff00ff00u);
    sceGuDrawArray(GU_TRIANGLE_STRIP,
                   GU_WEIGHT_32BITF | GU_WEIGHTS(2) | GU_VERTEX_32BITF, 4,
                   NULL, v);
  }
  sceGuFinish();
  sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

  expect("s8-inside", 121, 85, WHITE);
  expect("s8-edge-outside", 119, 85, BACK);
  expect("s16-stride", 180, 204, RED);
  expect("u8-uv-left", 330, 68, RED);
  expect("u8-uv-right", 390, 68, GREEN);
  expect("through-ignores-light", 316, 216, GREEN);
  expect("no-normal-lit", 48, 217, WHITE);
  expect("reversed-normal-dark", 120, 217, 0x0000u);
  /* Midway frame spans y clip -0.2..-0.6, screen 163..217. */
  expect("morph-mid", 288, 190, BLUE);
  /* Half of +0.4 moves x clip 0.3..0.5 to 0.5..0.7, screen 360..408. */
  expect("skin-mid", 384, 54, GREEN);

  printf("vertex-pipeline cases=%u passed=%u sync=%d %s\n", (unsigned)cases,
         (unsigned)passed, sync,
         passed == cases && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
