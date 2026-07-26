#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuAlphaMask", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define V(c, px, py) {c, px, py, 32768.0f}

/* 0x5a & 0xa5 == 0: must fail equality with (0xff & 0xa5). */
static const VitaMipsGeVertexBasic2D rejected[]
    __attribute__((aligned(16))) = {
  V(0x5a00ffffu, 100.0f, 60.0f),
  V(0x5a00ffffu, 220.0f, 210.0f)
};

/* 0xa5 & 0xa5 == 0xff & 0xa5: must pass despite raw alpha != ref. */
static const VitaMipsGeVertexBasic2D accepted[]
    __attribute__((aligned(16))) = {
  V(0xa500ff00u, 280.0f, 60.0f),
  V(0xa500ff00u, 400.0f, 210.0f)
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

  printf("VitaMips GU masked alpha test\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceGuStart(GU_DIRECT, list);
  /* A real PSP program must claim an explicit, legal draw target before
     drawing - relying on whatever the loader left latched is undefined
     behavior on real hardware. 8888 to preserve the alpha values this
     sample tests. */
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, 512);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

  sceGuAlphaFunc(GU_EQUAL, 0xff, 0xa5);
  sceGuEnable(GU_ALPHA_TEST);
  sprite(rejected);
  sprite(accepted);
  sceGuDisable(GU_ALPHA_TEST);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_8888,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GU alpha mask bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
