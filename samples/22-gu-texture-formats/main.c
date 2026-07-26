#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>
#include <psputils.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuTextureFormats", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define RED    0xff0000ffu
#define GREEN  0xff00ff00u
#define BLUE   0xffff0000u
#define YELLOW 0xff00ffffu

#define ROW16(r, g) r, r, r, r, g, g, g, g
#define ROW8(r, g)  r, r, r, r, g, g, g, g
#define ROW4(r, g)  ((uint8_t)((r) | ((r) << 4))), \
                    ((uint8_t)((r) | ((r) << 4))), \
                    ((uint8_t)((g) | ((g) << 4))), \
                    ((uint8_t)((g) | ((g) << 4)))

typedef struct TextureVertex {
  uint16_t u;
  uint16_t v;
  uint32_t color;
  int16_t x;
  int16_t y;
  int16_t z;
  uint16_t padding;
} TextureVertex;

_Static_assert(sizeof(TextureVertex) == 16, "PSP textured vertex stride");

static uint16_t texture565[64] __attribute__((aligned(64)));

static const uint16_t texture5551[64] __attribute__((aligned(16))) = {
  ROW16(0x801f, 0x83e0), ROW16(0x801f, 0x83e0),
  ROW16(0x801f, 0x83e0), ROW16(0x801f, 0x83e0),
  ROW16(0xfc00, 0x83ff), ROW16(0xfc00, 0x83ff),
  ROW16(0xfc00, 0x83ff), ROW16(0xfc00, 0x83ff)
};

static const uint16_t texture4444[64] __attribute__((aligned(16))) = {
  ROW16(0xf00f, 0xf0f0), ROW16(0xf00f, 0xf0f0),
  ROW16(0xf00f, 0xf0f0), ROW16(0xf00f, 0xf0f0),
  ROW16(0xff00, 0xf0ff), ROW16(0xff00, 0xf0ff),
  ROW16(0xff00, 0xf0ff), ROW16(0xff00, 0xf0ff)
};

static const uint8_t texture_t4[32] __attribute__((aligned(16))) = {
  ROW4(1, 2), ROW4(1, 2), ROW4(1, 2), ROW4(1, 2),
  ROW4(3, 4), ROW4(3, 4), ROW4(3, 4), ROW4(3, 4)
};

static const uint8_t texture_t8[64] __attribute__((aligned(16))) = {
  ROW8(1, 2), ROW8(1, 2), ROW8(1, 2), ROW8(1, 2),
  ROW8(3, 4), ROW8(3, 4), ROW8(3, 4), ROW8(3, 4)
};

static const uint16_t clut16_5650[16] __attribute__((aligned(16))) = {
  [1] = 0x001f, [2] = 0x07e0, [3] = 0xf800, [4] = 0x07ff
};

static const uint32_t clut256[256] __attribute__((aligned(16))) = {
  [1] = RED, [2] = GREEN, [3] = BLUE, [4] = YELLOW
};

static void build_dynamic_texture(void)
{
  uint32_t y;
  uint32_t x;
  for (y = 0u; y < 8u; y++) {
    for (x = 0u; x < 8u; x++) {
      if (y < 4u)
        texture565[y * 8u + x] = x < 4u ? 0x001f : 0x07e0;
      else
        texture565[y * 8u + x] = x < 4u ? 0xf800 : 0x07ff;
    }
  }
  /* As on PSP, the CPU publishes mutable texture data before GE reads it. */
  sceKernelDcacheWritebackRange(texture565, sizeof(texture565));
}

static void draw_texture(const void *pixels, int format,
                         int x0, int x1)
{
  TextureVertex *vertices = sceGuGetMemory(2u * sizeof(*vertices));
  vertices[0] = (TextureVertex){0, 0, 0xffffffffu,
                                (int16_t)x0, 72, 32767, 0};
  vertices[1] = (TextureVertex){8, 8, 0xffffffffu,
                                (int16_t)x1, 200, 32767, 0};
  sceGuTexMode(format, 0, 0, 0);
  sceGuTexImage(0, 8, 8, 8, pixels);
  sceGuDrawArray(GU_SPRITES,
                 GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT |
                     GU_TRANSFORM_2D,
                 2, NULL, vertices);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;
  unsigned int direct_lists;
  int pass;

  printf("VitaMips GU direct and CLUT textures\n");
  build_dynamic_texture();
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceGuStart(GU_DIRECT, list);
  /* A real PSP program must claim an explicit, legal draw target before
     drawing - relying on whatever the loader left latched is undefined
     behavior on real hardware. 8888 to preserve the 5551/4444 texture
     alpha this sample draws. */
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, 512);
  sceGuDepthBuffer((void *)0x88000, 512);
  sceGuDisable(GU_LIGHTING);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuEnable(GU_TEXTURE_2D);

  draw_texture(texture565, GU_PSM_5650, 10, 94);
  draw_texture(texture5551, GU_PSM_5551, 104, 188);
  draw_texture(texture4444, GU_PSM_4444, 198, 282);
  sceGuClutMode(GU_PSM_5650, 0, 0x0f, 0);
  sceGuClutLoad(1, clut16_5650);
  draw_texture(texture_t4, GU_PSM_T4, 292, 376);
  sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
  sceGuClutLoad(32, clut256);
  draw_texture(texture_t8, GU_PSM_T8, 386, 470);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_8888,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  direct_lists = (unsigned int)vitamips_ge_direct_list_count();
  pass = sync_result == PSP_GE_LIST_DONE && direct_lists >= 1u;
  printf("GU texture formats bytes=%d sync=%d direct=%u %s\n",
         finish_bytes, sync_result, direct_lists, pass ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
