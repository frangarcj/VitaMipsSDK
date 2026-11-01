#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumPerspective", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define RGB565(r, g, b) ((uint16_t)((r) | ((g) << 5) | ((b) << 11)))

typedef struct CompactVertex {
  uint16_t color;
  int16_t x;
  int16_t y;
  int16_t z;
} CompactVertex;

_Static_assert(sizeof(CompactVertex) == 8, "PSP compact vertex stride");

int main(void)
{
  static const CompactVertex vertices[8] __attribute__((aligned(16))) = {
    {RGB565(31,  0,  0), -16384, -16384, -16384},
    {RGB565( 0, 63,  0),  16384, -16384, -16384},
    {RGB565( 0,  0, 31), -16384,  16384, -16384},
    {RGB565(31, 63,  0),  16384,  16384, -16384},
    {RGB565(31,  0, 31), -16384, -16384,  16384},
    {RGB565( 0, 63, 31),  16384, -16384,  16384},
    {RGB565(31, 31, 31), -16384,  16384,  16384},
    {RGB565(16, 63, 31),  16384,  16384,  16384}
  };
  static const uint8_t indices[36] __attribute__((aligned(16))) = {
    4, 5, 6, 6, 5, 7,
    1, 0, 3, 3, 0, 2,
    0, 4, 2, 2, 4, 6,
    5, 1, 7, 7, 1, 3,
    2, 6, 3, 3, 6, 7,
    0, 1, 4, 4, 1, 5
  };
  const ScePspFVector3 view_translation = {0.0f, 0.0f, -3.0f};
  const ScePspFVector3 rotation = {0.45f, 0.62f, 0.18f};
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GUM perspective compact cube\n");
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
  sceGuDisable(GU_CULL_FACE);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuDepthRange(65535, 0);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
  sceGuDepthFunc(GU_GEQUAL);
  sceGuDepthMask(0);
  sceGuEnable(GU_DEPTH_TEST);

  sceGumMatrixMode(GU_PROJECTION);
  sceGumLoadIdentity();
  sceGumPerspective(60.0f, 480.0f / 272.0f, 0.5f, 10.0f);
  sceGumMatrixMode(GU_VIEW);
  sceGumLoadIdentity();
  sceGumTranslate(&view_translation);
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();
  sceGumRotateXYZ(&rotation);

  sceGumDrawArray(GU_TRIANGLES,
                  GU_COLOR_5650 | GU_VERTEX_16BIT | GU_INDEX_8BIT |
                      GU_TRANSFORM_3D,
                  36, indices, vertices);
  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM perspective list bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");

  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
