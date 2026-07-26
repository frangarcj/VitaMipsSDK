#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

#include "vitamips_lena_tim.h"

PSP_MODULE_INFO("VitaMipsGuLena", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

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
_Static_assert(VITAMIPS_LENA_TIM_LENGTH == 32788u, "Lena TIM length");

int main(void)
{
  const void *pixels = vitamips_lena_tim + VITAMIPS_LENA_PIXELS_OFFSET;
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  TextureVertex *vertices;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GU SuperPSX Lena texture\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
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
  sceGuTexMode(GU_PSM_5551, 0, 0, 0);
  sceGuTexImage(0, VITAMIPS_LENA_WIDTH, VITAMIPS_LENA_HEIGHT,
                VITAMIPS_LENA_WIDTH, pixels);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
  sceGuTexFilter(GU_LINEAR, GU_LINEAR);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuEnable(GU_TEXTURE_2D);

  vertices = sceGuGetMemory(2u * sizeof(*vertices));
  vertices[0] = (TextureVertex){0, 0, 0xffffffffu, 112, 8, 32767, 0};
  vertices[1] = (TextureVertex){VITAMIPS_LENA_WIDTH, VITAMIPS_LENA_HEIGHT,
                                0xffffffffu, 368, 264, 32767, 0};
  sceGuDrawArray(GU_SPRITES,
                 GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT |
                     GU_TRANSFORM_2D,
                 2, NULL, vertices);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_8888,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GU Lena bytes=%d sync=%d %s\n", finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
