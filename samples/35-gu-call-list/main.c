#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuCallList", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define V(c, px, py) {c, px, py, 32768.0f}

static const VitaMipsGeVertexBasic2D red_triangle[]
    __attribute__((aligned(16))) = {
  V(0xff0000ffu, 40.0f, 60.0f),
  V(0xff0000ffu, 200.0f, 60.0f),
  V(0xff0000ffu, 120.0f, 200.0f)
};

static const VitaMipsGeVertexBasic2D green_triangle[]
    __attribute__((aligned(16))) = {
  V(0xff00ff00u, 280.0f, 60.0f),
  V(0xff00ff00u, 440.0f, 60.0f),
  V(0xff00ff00u, 360.0f, 200.0f)
};

static const VitaMipsGeVertexBasic2D blue_triangle[]
    __attribute__((aligned(16))) = {
  V(0xffff0000u, 200.0f, 220.0f),
  V(0xffff0000u, 360.0f, 220.0f),
  V(0xffff0000u, 280.0f, 120.0f)
};

static volatile int g_signal_ids[8];
static volatile int g_signal_count;
static volatile int g_finish_id = -1;
static volatile int g_finish_count;

static void on_signal(int id)
{
  if (g_signal_count < 8)
    g_signal_ids[g_signal_count] = id;
  g_signal_count++;
}

static void on_finish(int id)
{
  g_finish_id = id;
  g_finish_count++;
}

static void triangle(const VitaMipsGeVertexBasic2D *vertices)
{
  sceGuDrawArray(GU_TRIANGLES,
                 GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 3, NULL, vertices);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  void *sub = (void *)(uintptr_t)(VITAMIPS_GE_LIST_ARENA_ADDR + 0x20000u);
  int sub_bytes;
  int finish_bytes;
  int sync_result;
  int pass;

  printf("VitaMips GU call list test\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceGuSetCallback(GU_CALLBACK_SIGNAL, on_signal);
  sceGuSetCallback(GU_CALLBACK_FINISH, on_finish);

  /* Record the callee once; a GU_CALL context finish emits a bare RET. */
  sceGuStart(GU_CALL, sub);
  triangle(green_triangle);
  sub_bytes = sceGuFinish();

  sceGuStart(GU_DIRECT, list);
  /* A real PSP program must claim an explicit, legal draw target before
     drawing - relying on whatever the loader left latched is undefined
     behavior on real hardware. */
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0x00181008u);
  sceGuClear(GU_COLOR_BUFFER_BIT);

  triangle(red_triangle);
  sceGuSignal(GU_BEHAVIOR_SUSPEND, 0x51);
  sceGuCallList(sub);
  sceGuSignal(GU_BEHAVIOR_CONTINUE, 0x52);
  triangle(blue_triangle);

  finish_bytes = (int)sceGuFinishId(0x77u);
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);

  pass = sync_result == PSP_GE_LIST_DONE &&
         g_signal_count == 2 &&
         g_signal_ids[0] == 0x51 && g_signal_ids[1] == 0x52 &&
         g_finish_count == 1 && g_finish_id == 0x77;
  printf("GU call list bytes=%d sub=%d sync=%d signals=%d:%02x,%02x "
         "finish=%d:%02x %s\n",
         finish_bytes, sub_bytes, sync_result,
         g_signal_count, g_signal_ids[0], g_signal_ids[1],
         g_finish_count, g_finish_id,
         pass ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
