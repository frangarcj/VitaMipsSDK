#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuAlphaBlend", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define V(c, px, py) {c, px, py, 32768.0f}

static const VitaMipsGeVertexBasic2D blue_base[]
    __attribute__((aligned(16))) = {
  V(0xffff0000u, 30.0f, 40.0f),
  V(0xffff0000u, 190.0f, 220.0f)
};

static const VitaMipsGeVertexBasic2D half_red[]
    __attribute__((aligned(16))) = {
  V(0x800000ffu, 30.0f, 40.0f),
  V(0x800000ffu, 190.0f, 220.0f)
};

static const VitaMipsGeVertexBasic2D alpha_low[]
    __attribute__((aligned(16))) = {
  V(0x4000ffffu, 220.0f, 70.0f),
  V(0x4000ffffu, 310.0f, 200.0f)
};

static const VitaMipsGeVertexBasic2D alpha_high[]
    __attribute__((aligned(16))) = {
  V(0xc000ff00u, 350.0f, 70.0f),
  V(0xc000ff00u, 440.0f, 200.0f)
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

  printf("VitaMips GU alpha test and blend\n");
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
  sceGuDisable(GU_ALPHA_TEST);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

  sprite(blue_base);
  sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
  sceGuEnable(GU_BLEND);
  sprite(half_red);
  sceGuDisable(GU_BLEND);

  sceGuAlphaFunc(GU_GREATER, 0x80, 0xff);
  sceGuEnable(GU_ALPHA_TEST);
  sprite(alpha_low);
  sprite(alpha_high);
  sceGuDisable(GU_ALPHA_TEST);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_8888,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GU alpha/blend bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
