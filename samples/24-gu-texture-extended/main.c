#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>
#include <psputils.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuTextureExtended", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define RED    0xff0000ffu
#define GREEN  0xff00ff00u
#define BLUE   0xffff0000u
#define YELLOW 0xff00ffffu

#define ROW16(r, g) r, r, r, r, g, g, g, g
#define ROW16_PAD(r, g) ROW16(r, g), 0, 0, 0, 0, 0, 0, 0, 0
#define ROW32(r, g) r, r, r, r, g, g, g, g
#define LE16(value) ((value) & 0xffu), (((value) >> 8) & 0xffu)
#define DXT1_SOLID(color) \
  0, 0, 0, 0, LE16(color), 0, 0
#define DXT3_SOLID(color) \
  DXT1_SOLID(color), 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
#define DXT5_SOLID(color) \
  DXT1_SOLID(color), 0, 0, 0, 0, 0, 0, 0xff, 0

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

static uint16_t texture_t16[128] __attribute__((aligned(16))) = {
  ROW16_PAD(0x10, 0x20), ROW16_PAD(0x10, 0x20),
  ROW16_PAD(0x10, 0x20), ROW16_PAD(0x10, 0x20),
  ROW16_PAD(0x30, 0x40), ROW16_PAD(0x30, 0x40),
  ROW16_PAD(0x30, 0x40), ROW16_PAD(0x30, 0x40)
};

static const uint32_t texture_t32[64] __attribute__((aligned(16))) = {
  ROW32(0x100, 0x200), ROW32(0x100, 0x200),
  ROW32(0x100, 0x200), ROW32(0x100, 0x200),
  ROW32(0x300, 0x400), ROW32(0x300, 0x400),
  ROW32(0x300, 0x400), ROW32(0x300, 0x400)
};

/* PSP stores DXT selector rows before endpoints and alpha after color. */
static const uint8_t texture_dxt1[32] __attribute__((aligned(16))) = {
  DXT1_SOLID(0xf800), DXT1_SOLID(0x07e0),
  DXT1_SOLID(0x001f), DXT1_SOLID(0xffe0)
};

static const uint8_t texture_dxt3[64] __attribute__((aligned(16))) = {
  DXT3_SOLID(0xf800), DXT3_SOLID(0x07e0),
  DXT3_SOLID(0x001f), DXT3_SOLID(0xffe0)
};

static const uint8_t texture_dxt5[64] __attribute__((aligned(16))) = {
  DXT5_SOLID(0xf800), DXT5_SOLID(0x07e0),
  DXT5_SOLID(0x001f), DXT5_SOLID(0xffe0)
};

static const uint32_t clut256[256] __attribute__((aligned(16))) = {
  [1] = RED, [2] = GREEN, [3] = BLUE, [4] = YELLOW
};

static void draw_texture(const void *pixels, int format, int x0, int x1)
{
  TextureVertex *vertices = sceGuGetMemory(2u * sizeof(*vertices));
  vertices[0] = (TextureVertex){0, 0, 0xffffffffu,
                                (int16_t)x0, 72, 32767, 0};
  vertices[1] = (TextureVertex){8, 8, 0xffffffffu,
                                (int16_t)x1, 200, 32767, 0};
  sceGuTexMode(format, 0, 0, 0);
  sceGuTexImage(0, 8, 8, format == GU_PSM_T16 ? 16 : 8, pixels);
  sceGuDrawArray(GU_SPRITES,
                 GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT |
                     GU_TRANSFORM_2D,
                 2, NULL, vertices);
}

static int draw_frame(void *list, int *finish_bytes)
{
  int sync_result;

  sceGuStart(GU_DIRECT, list);
  /* A real PSP program must claim an explicit, legal draw target before
     drawing - relying on whatever the loader left latched is undefined
     behavior on real hardware. */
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

  sceGuClutMode(GU_PSM_8888, 4, 0xff, 0);
  sceGuClutLoad(32, clut256);
  draw_texture(texture_t16, GU_PSM_T16, 10, 94);
  sceGuClutMode(GU_PSM_8888, 8, 0xff, 0);
  draw_texture(texture_t32, GU_PSM_T32, 104, 188);
  draw_texture(texture_dxt1, GU_PSM_DXT1, 198, 282);
  draw_texture(texture_dxt3, GU_PSM_DXT3, 292, 376);
  draw_texture(texture_dxt5, GU_PSM_DXT5, 386, 470);

  *finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_8888,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  return sync_result;
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes[2];
  int sync_result[2];

  printf("VitaMips GU T16/T32 and DXT textures\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sync_result[0] = draw_frame(list, &finish_bytes[0]);
  /* Change source bytes outside the visible 8x8 image. The second list must
   * miss T16 by content while producing the exact same framebuffer. */
  texture_t16[8] = 0x1234u;
  sceKernelDcacheWritebackRange(texture_t16, sizeof(texture_t16));
  sync_result[1] = draw_frame(list, &finish_bytes[1]);
  printf("GU extended texture formats bytes=%d/%d sync=%d/%d %s\n",
         finish_bytes[0], finish_bytes[1], sync_result[0], sync_result[1],
         sync_result[0] == PSP_GE_LIST_DONE &&
             sync_result[1] == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
