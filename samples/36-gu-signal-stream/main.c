#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuSignalStream", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define V(c, px, py) {c, px, py, 32768.0f}

static const VitaMipsGeVertexBasic2D red_triangle[]
    __attribute__((aligned(16))) = {
  V(0xff0000ffu, 40.0f, 60.0f),
  V(0xff0000ffu, 200.0f, 60.0f),
  V(0xff0000ffu, 120.0f, 200.0f)
};

/* Rewritten by the SUSPEND signal handler between the two list segments:
   the second segment must sample the handler's bytes, not the originals. */
static VitaMipsGeVertexBasic2D streamed_triangle[3]
    __attribute__((aligned(16)));

static volatile int g_signal_id = -1;
static volatile int g_signal_count;
static volatile int g_finish_id = -1;
static volatile int g_finish_count;

static void set_streamed_color(uint32_t color)
{
  streamed_triangle[0].color = color;
  streamed_triangle[1].color = color;
  streamed_triangle[2].color = color;
  sceKernelDcacheWritebackRange(streamed_triangle,
                                sizeof(streamed_triangle));
}

static void on_signal(int id)
{
  g_signal_id = id;
  g_signal_count++;
  /* Cyan replaces magenta before the continuation segment draws. */
  set_streamed_color(0xffffff00u);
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
  int finish_bytes;
  int sync_result;
  int pass;

  printf("VitaMips GU signal stream test\n");
  streamed_triangle[0] = (VitaMipsGeVertexBasic2D)V(0u, 280.0f, 60.0f);
  streamed_triangle[1] = (VitaMipsGeVertexBasic2D)V(0u, 440.0f, 60.0f);
  streamed_triangle[2] = (VitaMipsGeVertexBasic2D)V(0u, 360.0f, 200.0f);
  set_streamed_color(0xffff00ffu); /* magenta before the handler runs */

  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceGuSetCallback(GU_CALLBACK_SIGNAL, on_signal);
  sceGuSetCallback(GU_CALLBACK_FINISH, on_finish);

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
  /* sceGuSignal grants the stall right after its SIGNAL/END pair, so the
     first segment executes here and the handler recolors the vertices
     before the second segment is even recorded. */
  sceGuSignal(GU_BEHAVIOR_SUSPEND, 0x66);
  triangle(streamed_triangle);

  finish_bytes = (int)sceGuFinishId(0x88u);
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);

  pass = sync_result == PSP_GE_LIST_DONE &&
         g_signal_count == 1 && g_signal_id == 0x66 &&
         g_finish_count == 1 && g_finish_id == 0x88 &&
         vitamips_ge_span_count() >= 3u;
  printf("GU signal stream bytes=%d sync=%d spans=%u signals=%d:%02x "
         "finish=%d:%02x %s\n",
         finish_bytes, sync_result, (unsigned)vitamips_ge_span_count(),
         g_signal_count, g_signal_id, g_finish_count, g_finish_id,
         pass ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
