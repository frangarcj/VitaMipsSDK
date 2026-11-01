#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuFragmentOps", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* Every per-fragment operation GXM has no fixed function for, on an 8888 target
   cleared to grey with stencil (framebuffer alpha) 0x55. Each case draws one small
   sprite and reads its centre back exactly, alpha included: only stencil writes
   may change framebuffer alpha. Then 5650 for dither and native read-back. */
#define STRIDE 512u
#define BACK 0x00404040u
#define STENCIL 0x55u
#define SECOND_BUFFER 0x100000u

typedef struct { float u, v; uint32_t color; float x, y, z; } TexVertex;

static uint32_t tex_half[64] __attribute__((aligned(16)));
static uint32_t tex_pattern[64] __attribute__((aligned(16)));
static uint32_t slot;
static uint32_t failed;
static struct {
  const char *name;
  uint32_t want;
  uint32_t tolerance;
} results[32];

static void sprite(uint32_t color, const char *name, uint32_t want,
                   uint32_t tolerance)
{
  float x = 8.0f + (float)(slot % 20u) * 22.0f;
  float y = 20.0f + (float)(slot / 20u) * 22.0f;
  VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
  v[0] = (VitaMipsGeVertexBasic2D){color, x, y, 0.0f};
  v[1] = (VitaMipsGeVertexBasic2D){color, x + 16.0f, y + 16.0f, 0.0f};
  sceGuDrawArray(GU_SPRITES,
                 GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 2, NULL, v);
  results[slot].name = name;
  results[slot].want = want;
  results[slot].tolerance = tolerance;
  slot++;
}

static void tex_sprite(uint32_t *texels, uint32_t color, const char *name,
                       uint32_t want)
{
  float x = 8.0f + (float)(slot % 20u) * 22.0f;
  float y = 20.0f + (float)(slot / 20u) * 22.0f;
  TexVertex *v = sceGuGetMemory(2u * sizeof(*v));
  v[0] = (TexVertex){0.0f, 0.0f, color, x, y, 0.0f};
  v[1] = (TexVertex){8.0f, 8.0f, color, x + 16.0f, y + 16.0f, 0.0f};
  sceGuTexImage(0, 8, 8, 8, texels);
  sceGuDrawArray(GU_SPRITES,
                 GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF |
                 GU_TRANSFORM_2D, 2, NULL, v);
  results[slot].name = name;
  results[slot].want = want;
  results[slot].tolerance = 3u;
  slot++;
}

static int channel_close(uint32_t got, uint32_t want, uint32_t shift,
                         uint32_t tolerance)
{
  int delta = (int)((got >> shift) & 0xffu) - (int)((want >> shift) & 0xffu);
  return (uint32_t)(delta < 0 ? -delta : delta) <= tolerance;
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  volatile uint32_t *fb = (volatile uint32_t *)(0xa0000000u |
      (uint32_t)(uintptr_t)sceGeEdramGetAddr());
  volatile uint16_t *fb565 = (volatile uint16_t *)(0xa0000000u |
      ((uint32_t)(uintptr_t)sceGeEdramGetAddr() + SECOND_BUFFER));
  uint32_t index;
  int sync;

  printf("VitaMips GU fragment ops\n");
  if (sceGuInit() < 0) {
    sceKernelExitGame();
    return 1;
  }
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE,
                        PSP_DISPLAY_PIXEL_FORMAT_8888,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  for (index = 0; index < 64u; index++) {
    tex_half[index] = 0x800000ffu;    /* red, half alpha */
    tex_pattern[index] = 0xffff8010u; /* r=10 g=80 b=ff */
  }
  sceKernelDcacheWritebackRange(tex_half, sizeof(tex_half));
  sceKernelDcacheWritebackRange(tex_pattern, sizeof(tex_pattern));

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, STRIDE);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuShadeModel(GU_SMOOTH);
  sceGuClearColor(BACK);
  sceGuClearStencil(STENCIL);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT);

  /* Control: a plain opaque draw changes colour, never alpha. */
  sprite(0xff00ff00u, "plain-opaque", 0x0000ff00u, 0u);

  /* Texture functions. p = 00ff00 (green) unless noted. */
  sceGuEnable(GU_TEXTURE_2D);
  sceGuTexMode(GU_PSM_8888, 0, 0, 0);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuTexFlush();
  sceGuTexFunc(GU_TFX_DECAL, GU_TCC_RGBA);
  tex_sprite(tex_half, 0xff00ff00u, "decal-rgba", 0x00007f80u);
  sceGuTexFunc(GU_TFX_DECAL, GU_TCC_RGB);
  tex_sprite(tex_half, 0xff00ff00u, "decal-rgb", 0x000000ffu);
  sceGuTexEnvColor(0x000000ffu);
  sceGuTexFunc(GU_TFX_BLEND, GU_TCC_RGB);
  /* mix(p, env, t): r=mix(40,ff,10/ff) g=mix(40,00,80/ff) b=mix(40,00,1). */
  tex_sprite(tex_pattern, 0xff404040u, "blend-env", 0x0000204cu);
  sceGuTexFunc(GU_TFX_ADD, GU_TCC_RGB);
  tex_sprite(tex_pattern, 0xff202020u, "add", 0x00ffa030u);
  /* Modulate doubled: 2 * p * t, saturated. p=404040 */
  sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
  sceGuSendCommandi(0xc9, 0x10000);
  tex_sprite(tex_pattern, 0xff404040u, "modulate-double", 0x0080400aU);
  sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
  sceGuDisable(GU_TEXTURE_2D);

  /* Colour test with and without a mask. */
  sceGuEnable(GU_COLOR_TEST);
  sceGuColorFunc(GU_EQUAL, 0x00123456u, 0x00ffffffu);
  sprite(0xff123456u, "ctest-equal-pass", 0x00123456u, 0u);
  sprite(0xff123457u, "ctest-equal-fail", BACK, 0u);
  sceGuColorFunc(GU_NOTEQUAL, 0x00123456u, 0x00ffffffu);
  sprite(0xff123456u, "ctest-notequal-fail", BACK, 0u);
  sceGuColorFunc(GU_EQUAL, 0x00123400u, 0x00ffff00u);
  sprite(0xff1234aaU, "ctest-masked-pass", 0x001234aau, 0u);
  sceGuDisable(GU_COLOR_TEST);

  /* Logic ops over the grey background. */
  sceGuEnable(GU_COLOR_LOGIC_OP);
  sceGuLogicalOp(GU_XOR);
  sprite(0xffffffffu, "logic-xor", 0x00bfbfbfu, 0u);
  sceGuLogicalOp(GU_AND);
  sprite(0xff0f4f0fu, "logic-and", 0x00004000u, 0u);
  sceGuDisable(GU_COLOR_LOGIC_OP);

  /* Pixel mask: set bits are protected. */
  sceGuPixelMask(0x0000ff00u);
  sprite(0xffffffffu, "pixel-mask", 0x00ff40ffu, 0u);
  sceGuPixelMask(0u);

  /* Blends GXM has no fixed function for. */
  sceGuEnable(GU_BLEND);
  sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0x808080u, 0x404040u);
  sprite(0xffffffffu, "blend-fix", 0x00909090u, 3u);
  /* Source factor 6 is 2*srcA; dest FIX 0: 2 * 0.25 * ff. */
  sceGuBlendFunc(GU_ADD, 6, GU_FIX, 0u, 0u);
  sprite(0x40ffffffu, "blend-2srca", 0x00808080u, 3u);
  sceGuBlendFunc(GU_ABS, GU_FIX, GU_FIX, 0xffffffu, 0xffffffu);
  sprite(0xff101010u, "blend-abs", 0x00303030u, 1u);
  /* A representable blend still preserves alpha. */
  sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0u, 0u);
  sprite(0x80ffffffu, "blend-plain", 0x009f9f9fu, 2u);
  sceGuDisable(GU_BLEND);

  /* ORIGIN makes later addresses relative to itself; OFFSET takes that back. */
  sceGuSendCommandi(0x14, 0);
  sceGuSendCommandi(0x13, 0);
  sprite(0xffff00ffu, "after-origin", 0x00ff00ffu, 0u);

  sceGuFinish();
  sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

  for (index = 0; index < slot; index++) {
    uint32_t x = 16u + (index % 20u) * 22u;
    uint32_t y = 28u + (index / 20u) * 22u;
    uint32_t got = fb[y * STRIDE + x];
    uint32_t want = results[index].want;
    uint32_t tolerance = results[index].tolerance;
    int ok = channel_close(got, want, 0u, tolerance) &&
        channel_close(got, want, 8u, tolerance) &&
        channel_close(got, want, 16u, tolerance) && (got >> 24) == STENCIL;
    if (!ok)
      failed++;
    printf("frag %s got=%08x want=%02x%06x %s\n", results[index].name,
           (unsigned)got, (unsigned)STENCIL, (unsigned)want, ok ? "ok" : "BAD");
  }

  /* 5650: dither, depth range, native read-back. */
  {
    static const ScePspIMatrix4 matrix = {
      {-4, 3, -4, 3}, {3, -4, 3, -4}, {-4, 3, -4, 3}, {3, -4, 3, -4}
    };
    VitaMipsGeVertexBasic2D *v;
    uint16_t a;
    uint16_t b;
    uint16_t xor_pixel;
    uint16_t range_out;
    uint16_t range_in;
    static const float identity[16] = {
      1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
      0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
    };
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBufferList(GU_PSM_5650, (void *)SECOND_BUFFER, STRIDE);
    sceGuClearColor(0xff404040u);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuSetDither(&matrix);
    sceGuEnable(GU_DITHER);
    v = sceGuGetMemory(2u * sizeof(*v));
    /* 0x86 sits mid 5-bit step: +3 and -4 land on different steps. */
    v[0] = (VitaMipsGeVertexBasic2D){0xff868686u, 8.0f, 8.0f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){0xff868686u, 40.0f, 40.0f, 0.0f};
    sceGuDrawArray(GU_SPRITES,
                   GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   2, NULL, v);
    sceGuDisable(GU_DITHER);
    sceGuEnable(GU_COLOR_LOGIC_OP);
    sceGuLogicalOp(GU_XOR);
    v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (VitaMipsGeVertexBasic2D){0xffffffffu, 50.0f, 8.0f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){0xffffffffu, 80.0f, 40.0f, 0.0f};
    sceGuDrawArray(GU_SPRITES,
                   GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   2, NULL, v);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)identity);
    sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)identity);
    sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)identity);
    /* Clip z 0 lands at window z 32767: outside 40000..50000, then inside. */
    sceGuDepthRange(65535, 0);
    sceGuSendCommandi(0xd6, 40000);
    sceGuSendCommandi(0xd7, 50000);
    {
      static VitaMipsGeVertexBasic2D strip[8] __attribute__((aligned(16))) = {
        {0xffffffffu, -0.60f, 0.20f, 0.0f}, {0xffffffffu, -0.60f, 0.40f, 0.0f},
        {0xffffffffu, -0.40f, 0.20f, 0.0f}, {0xffffffffu, -0.40f, 0.40f, 0.0f},
        {0xffffffffu, -0.30f, 0.20f, 0.0f}, {0xffffffffu, -0.30f, 0.40f, 0.0f},
        {0xffffffffu, -0.10f, 0.20f, 0.0f}, {0xffffffffu, -0.10f, 0.40f, 0.0f}
      };
      sceKernelDcacheWritebackRange(strip, sizeof(strip));
      sceGuDrawArray(GU_TRIANGLE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF, 4,
                     NULL, strip);
      sceGuSendCommandi(0xd6, 30000);
      sceGuSendCommandi(0xd7, 35000);
      sceGuDrawArray(GU_TRIANGLE_STRIP, GU_COLOR_8888 | GU_VERTEX_32BITF, 4,
                     NULL, strip + 4);
      sceGuSendCommandi(0xd6, 0);
      sceGuSendCommandi(0xd7, 65535);
    }
    sceGuFinish();
    sync |= sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBufferList(GU_PSM_8888, (void *)0, STRIDE);
    sceGuFinish();
    sync |= sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    a = fb565[20u * STRIDE + 20u];
    b = fb565[20u * STRIDE + 21u];
    xor_pixel = fb565[20u * STRIDE + 60u];
    /* x = 240 + 240 * clip, y = 136 - 136 * clip. */
    range_out = fb565[95u * STRIDE + 120u];
    range_in = fb565[95u * STRIDE + 192u];
    printf("frag5650 dither a=%04x b=%04x xor=%04x range-out=%04x "
           "range-in=%04x\n", a, b, xor_pixel, range_out, range_in);
    /* 0x40 in 5650 is r=8 g=16 b=8 (0x4208); xor with all ones inverts. */
    if (a == b)
      failed++;
    if (xor_pixel != (uint16_t)~0x4208u)
      failed++;
    if (range_out != 0x4208u)
      failed++;
    if (range_in != 0xffffu)
      failed++;
  }

  printf("fragment-ops failed=%u sync=%d %s\n", (unsigned)failed, sync,
         failed == 0u && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
