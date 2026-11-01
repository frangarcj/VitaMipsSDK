#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuCompositeLayout", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

typedef struct CompositeVertex {
  int16_t u;
  int16_t v;
  uint32_t color;
  int8_t nx;
  int8_t ny;
  int8_t nz;
  uint8_t normal_padding;
  int16_t x;
  int16_t y;
  int16_t z;
  uint16_t stride_padding;
} CompositeVertex;

_Static_assert(sizeof(CompositeVertex) == 20, "PSP composite stride");
_Static_assert(offsetof(CompositeVertex, color) == 4, "PSP color offset");
_Static_assert(offsetof(CompositeVertex, nx) == 8, "PSP normal offset");
_Static_assert(offsetof(CompositeVertex, x) == 12, "PSP position offset");

int main(void)
{
  static const CompositeVertex vertices[3] __attribute__((aligned(16))) = {
    {128,   0, 0xff0000ffu,   0,   0, 127, 0, 240,  36, 32767, 0},
    {  0, 128, 0xff00ff00u,   0, 127,   0, 0,  72, 232, 32767, 0},
    {256, 128, 0xffff0000u, 127,   0,   0, 0, 408, 232, 32767, 0}
  };
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GU composite vertex layout\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceGuStart(GU_DIRECT, list);
  sceGuShadeModel(GU_SMOOTH);
  /* A real PSP program must claim an explicit, legal draw target before
     drawing - relying on whatever the loader left latched is undefined
     behavior on real hardware. */
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDepthBuffer((void *)0x44000, 512);
  sceGuDisable(GU_TEXTURE_2D);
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
  sceGuDrawArray(GU_TRIANGLES,
                 GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_NORMAL_8BIT |
                     GU_VERTEX_16BIT | GU_TRANSFORM_2D,
                 3, NULL, vertices);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GU composite layout bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
