#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspthreadman.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGeFinishRetire", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* The non-blocking half of the GE sync contract. A heavy draw keeps the GPU
   busy well past the decoder's retirement while the MIPS polls without ever
   blocking: sceGeDrawSync(1) must report DRAWING until the GE wrote memory,
   and finish_func, which Sony runs from the GE's finish interrupt, must find
   the final pixel already there. A finish delivered at decode time reads the
   sentinel or the clear colour instead. */
#define LAYERS 250u
#define STRIDE 512u
#define PROBE_X 240u
#define PROBE_Y 136u
#define SENTINEL 0x1234u
#define ITERATIONS 3u
#define POLL_TIMEOUT_US 3000000u

static const uint32_t colors[ITERATIONS] = {
  0xff0000ffu, 0xff00ff00u, 0xffff0000u
};
/* PSP 5650 keeps red in the low bits. */
static const uint16_t expected[ITERATIONS] = { 0x001fu, 0x07e0u, 0xf800u };

static volatile uint16_t *probe;
static volatile int finish_count;
static volatile uint16_t finish_pixel;

static void on_finish(int id)
{
  (void)id;
  finish_pixel = *probe;
  finish_count++;
}

static void record(void *list, uint32_t layers, uint32_t final_color)
{
  VitaMipsGeVertexBasic2D *vertices;
  uint32_t layer;
  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, STRIDE);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  sceGuEnable(GU_BLEND);
  sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
  vertices = sceGuGetMemory(2u * layers * sizeof(*vertices));
  for (layer = 0; layer < layers; layer++) {
    uint32_t color = layer + 1u == layers ? final_color :
        (layer & 1u ? 0xff404040u : 0xff808080u);
    vertices[2u * layer] =
        (VitaMipsGeVertexBasic2D){color, 0.0f, 0.0f, 0.0f};
    vertices[2u * layer + 1u] =
        (VitaMipsGeVertexBasic2D){color, 480.0f, 272.0f, 0.0f};
  }
  sceGuDrawArray(GU_SPRITES,
                 GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 (int)(2u * layers), NULL, vertices);
  sceGuDisable(GU_BLEND);
  sceGuFinish();
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  uint32_t iteration;
  uint32_t passed = 0;
  int completed_after_sync;

  printf("VitaMips GE finish-after-retirement probe\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  probe = (volatile uint16_t *)(0xA0000000u |
      ((uint32_t)(uintptr_t)sceGeEdramGetAddr() +
       2u * (PROBE_Y * STRIDE + PROBE_X)));
  sceGuSetCallback(GU_CALLBACK_FINISH, on_finish);
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);

  /* The harness captures the first completed frame and freezes the guest
     clock while writing it; the measured iterations run after that. */
  record(list, 1u, 0xff808080u);
  sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  sceKernelDelayThread(5000000);

  for (iteration = 0; iteration < ITERATIONS; iteration++) {
    unsigned int start;
    unsigned int elapsed = 0;
    uint32_t polls = 0;
    uint32_t drawing = 0;
    uint32_t early_finish = 0;
    int state;
    int finished_on_done;
    uint16_t on_done;
    uint16_t finish_value;

    *probe = SENTINEL;
    finish_count = 0;
    finish_pixel = 0;
    record(list, LAYERS, colors[iteration]);
    start = sceKernelGetSystemTimeLow();
    for (;;) {
      state = sceGeDrawSync(1);
      polls++;
      if (state != PSP_GE_LIST_DONE) {
        if (state == PSP_GE_LIST_DRAWING_DONE)
          drawing++;
        if (finish_count != 0)
          early_finish++;
      } else {
        break;
      }
      elapsed = sceKernelGetSystemTimeLow() - start;
      if (elapsed > POLL_TIMEOUT_US)
        break;
      sceKernelDelayThread(1000);
    }
    on_done = *probe;
    finished_on_done = finish_count;
    finish_value = finish_pixel;
    if (state == PSP_GE_LIST_DONE && drawing != 0u && early_finish == 0u &&
        on_done == expected[iteration] && finished_on_done == 1 &&
        finish_value == expected[iteration])
      passed++;
    printf("finish-retire iter=%u polls=%u drawing=%u early=%u state=%d "
           "done=%04x finish=%d/%04x want=%04x us=%u\n",
           (unsigned)iteration, (unsigned)polls, (unsigned)drawing,
           (unsigned)early_finish, state, on_done, finished_on_done,
           finish_value, expected[iteration], elapsed);
  }

  /* A blocking sync must also leave nothing pending behind it. */
  finish_count = 0;
  record(list, LAYERS, colors[0]);
  sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  completed_after_sync = finish_count == 1 && finish_pixel == expected[0] &&
      sceGeDrawSync(1) == PSP_GE_LIST_DONE;

  printf("finish-retire iters=%u passed=%u/%u blocking=%d %s\n",
         (unsigned)ITERATIONS, (unsigned)passed, (unsigned)ITERATIONS,
         completed_after_sync,
         passed == ITERATIONS && completed_after_sync ? "PASS" : "FAIL");

  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
