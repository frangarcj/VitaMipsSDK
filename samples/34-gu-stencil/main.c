#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuStencil", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define V(c, px, py) {c, px, py, 32768.0f}

static const VitaMipsGeVertexBasic2D stencil_writer[]
    __attribute__((aligned(16))) = {
  V(0xff0000ffu, 100.0f, 60.0f),
  V(0xff0000ffu, 220.0f, 210.0f)
};

static const VitaMipsGeVertexBasic2D stencil_reader[]
    __attribute__((aligned(16))) = {
  V(0xff00ff00u, 80.0f, 60.0f),
  V(0xff00ff00u, 400.0f, 210.0f)
};

static void sprite(const VitaMipsGeVertexBasic2D *vertices)
{
  sceGuDrawArray(GU_SPRITES,
                 GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 2, NULL, vertices);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GU stencil test\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceGuStart(GU_DIRECT, list);
  /* A real PSP program must claim an explicit, legal draw target before
     drawing - relying on whatever the loader left latched is undefined
     behavior on real hardware. 8888 gives the full 8-bit stencil range
     (mask 0xff) this sample's GU_STENCIL_TEST relies on. */
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, 512);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0x00181008u);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT);

  sceGuStencilFunc(GU_ALWAYS, 1, 0xff);
  sceGuStencilOp(GU_KEEP, GU_KEEP, GU_REPLACE);
  sceGuEnable(GU_STENCIL_TEST);
  sprite(stencil_writer);

  sceGuStencilFunc(GU_EQUAL, 1, 0xff);
  sceGuStencilOp(GU_KEEP, GU_KEEP, GU_KEEP);
  sprite(stencil_reader);
  sceGuDisable(GU_STENCIL_TEST);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_8888,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GU stencil bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
