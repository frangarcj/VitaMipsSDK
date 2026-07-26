#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuTextureSwizzle", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define RED    0xff0000ffu
#define GREEN  0xff00ff00u
#define BLUE   0xffff0000u
#define YELLOW 0xff00ffffu
#define FOUR(value) value, value, value, value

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

/* Exact PSPSDK swizzle_fast layout for an 8x8 RGBA texture. Each 16-byte x
 * 8-row tile is contiguous: left half first, then right half. */
static const uint32_t texture[8 * 8] __attribute__((aligned(16))) = {
  FOUR(RED), FOUR(RED), FOUR(RED), FOUR(RED),
  FOUR(BLUE), FOUR(BLUE), FOUR(BLUE), FOUR(BLUE),
  FOUR(GREEN), FOUR(GREEN), FOUR(GREEN), FOUR(GREEN),
  FOUR(YELLOW), FOUR(YELLOW), FOUR(YELLOW), FOUR(YELLOW)
};

static const TextureVertex sprite[2] __attribute__((aligned(16))) = {
  {0, 0, 0xffffffffu,  96,  40, 32767, 0},
  {8, 8, 0xffffffffu, 384, 232, 32767, 0}
};

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GU PSP-swizzled RGBA8888 texture\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceGuStart(GU_DIRECT, list);
  /* A real PSP program must claim an explicit, legal draw target before
     drawing - relying on whatever the loader left latched is undefined
     behavior on real hardware. */
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDepthBuffer((void *)0x44000, 512);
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

  sceGuTexMode(GU_PSM_8888, 0, 0, 1);
  sceGuTexImage(0, 8, 8, 8, texture);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuEnable(GU_TEXTURE_2D);
  sceGuDrawArray(GU_SPRITES,
                 GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT |
                     GU_TRANSFORM_2D,
                 2, NULL, sprite);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GU swizzled texture bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
