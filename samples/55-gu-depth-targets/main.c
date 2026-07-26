#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuDepthTargets", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define DEPTH_A_OFFSET 0x44000u
#define DEPTH_B_OFFSET 0x88000u
#define DEPTH_STRIDE 512u

static void draw_panel(uint32_t color, float depth,
                       float x1, float y1, float x2, float y2)
{
  VitaMipsGeVertexBasic2D *vertices =
      sceGuGetMemory(2u * sizeof(*vertices));
  vertices[0] = (VitaMipsGeVertexBasic2D){color, x1, y1, depth};
  vertices[1] = (VitaMipsGeVertexBasic2D){color, x2, y2, depth};
  sceGuDrawArray(GU_SPRITES,
                 GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 2, NULL, vertices);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  uintptr_t edram;
  volatile uint16_t *depth_a;
  volatile uint16_t *depth_b;
  uint16_t a_left;
  uint16_t a_right;
  uint16_t b_left;
  uint16_t b_right;
  int wait;
  int finish_bytes;
  int sync_result;
  int pass;

  printf("VitaMips GU persistent depth targets test\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDepthBuffer((void *)DEPTH_A_OFFSET, DEPTH_STRIDE);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_BLEND);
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
  draw_panel(0xff0000ffu, 40000.0f, 60.0f, 60.0f, 210.0f, 220.0f);

  /* Target B starts independently at zero. */
  sceGuDepthBuffer((void *)DEPTH_B_OFFSET, DEPTH_STRIDE);
  sceGuClearDepth(0);
  sceGuClear(GU_DEPTH_BUFFER_BIT);
  draw_panel(0xff00ff00u, 50000.0f, 270.0f, 60.0f, 420.0f, 220.0f);

  /* Both lower-depth attempts must fail after switching back to each target. */
  sceGuDepthBuffer((void *)DEPTH_A_OFFSET, DEPTH_STRIDE);
  draw_panel(0xffff0000u, 35000.0f, 60.0f, 60.0f, 210.0f, 220.0f);
  sceGuDepthBuffer((void *)DEPTH_B_OFFSET, DEPTH_STRIDE);
  draw_panel(0xff00ffffu, 45000.0f, 270.0f, 60.0f, 420.0f, 220.0f);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);

  /* sceGuSync currently retires the decoded list before the asynchronous GXM
     fragment notification. Read the PSP-visible depth bytes only after the
     same conservative GPU-retirement delay used by sample 15's framebuffer
     oracle; scheduler-level sync is tracked separately. */
  for (wait = 0; wait < 30; wait++)
    sceDisplayWaitVblankStart();

  edram = (uintptr_t)sceGeEdramGetAddr();
  depth_a = (volatile uint16_t *)(0xA0000000u |
      (uint32_t)(edram + DEPTH_A_OFFSET));
  depth_b = (volatile uint16_t *)(0xA0000000u |
      (uint32_t)(edram + DEPTH_B_OFFSET));
  a_left = depth_a[140u * DEPTH_STRIDE + 135u];
  a_right = depth_a[140u * DEPTH_STRIDE + 345u];
  b_left = depth_b[140u * DEPTH_STRIDE + 135u];
  b_right = depth_b[140u * DEPTH_STRIDE + 345u];
  pass = sync_result == PSP_GE_LIST_DONE &&
      a_left == 40000u && a_right == 0u &&
      b_left == 0u && b_right == 50000u;
  printf("depth A=%u/%u B=%u/%u bytes=%d sync=%d %s\n",
         a_left, a_right, b_left, b_right, finish_bytes, sync_result,
         pass ? "PASS" : "FAIL");

  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
