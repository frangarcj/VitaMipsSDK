#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuBlendFix", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define V(c, px, py) {c, px, py, 32768.0f}

static const VitaMipsGeVertexBasic2D blue_base[]
    __attribute__((aligned(16))) = {
  V(0xffff0000u, 100.0f, 60.0f),
  V(0xffff0000u, 380.0f, 200.0f)
};

static const VitaMipsGeVertexBasic2D green_add[]
    __attribute__((aligned(16))) = {
  V(0xff00ff00u, 100.0f, 60.0f),
  V(0xff00ff00u, 220.0f, 200.0f)
};

static const VitaMipsGeVertexBasic2D red_replace[]
    __attribute__((aligned(16))) = {
  V(0xff0000ffu, 260.0f, 60.0f),
  V(0xff0000ffu, 380.0f, 200.0f)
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

  printf("VitaMips GU fixed blend test\n");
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
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0x00181008u);
  sceGuClear(GU_COLOR_BUFFER_BIT);

  sceGuDisable(GU_BLEND);
  sprite(blue_base);

  /* GU_FIX 0xffffff maps exactly to ONE: plain additive Cs + Cd, so
     green over blue must give exact cyan without rounding. */
  sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffffu, 0xffffffu);
  sceGuEnable(GU_BLEND);
  sprite(green_add);

  /* GU_FIX 0x000000 maps exactly to ZERO: Cs replaces Cd through the
     blender, leaving pure red over the blue base. */
  sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffffu, 0x000000u);
  sprite(red_replace);
  sceGuDisable(GU_BLEND);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GU blend fix bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
