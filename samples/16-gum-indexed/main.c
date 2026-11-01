#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumIndexed", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

int main(void)
{
  static const VitaMipsGeVertexBasic2D vertices[4]
      __attribute__((aligned(16))) = {
    {0xff0000ffu, -96.0f, -56.0f, 0.0f},
    {0xff00ff00u,  96.0f, -56.0f, 0.0f},
    {0xffff0000u, -96.0f,  56.0f, 0.0f},
    {0xffffffffu,  96.0f,  56.0f, 0.0f}
  };
  static const uint16_t indices[6] __attribute__((aligned(16))) = {
    0, 1, 2, 2, 1, 3
  };
  const ScePspFVector3 translation = {240.0f, 136.0f, 0.0f};
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips PSPSDK GUM indexed 3D\n");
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
  sceGuDisable(GU_DEPTH_TEST);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

  sceGumMatrixMode(GU_PROJECTION);
  sceGumLoadIdentity();
  sceGumOrtho(0.0f, 480.0f, 272.0f, 0.0f, -1.0f, 1.0f);
  sceGumMatrixMode(GU_VIEW);
  sceGumLoadIdentity();
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();
  sceGumTranslate(&translation);
  sceGumRotateZ(0.35f);

  sceGumDrawArray(GU_TRIANGLES,
                  GU_COLOR_8888 | GU_VERTEX_32BITF | GU_INDEX_16BIT |
                      GU_TRANSFORM_3D,
                  6, indices, vertices);
  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM indexed list bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");

  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
