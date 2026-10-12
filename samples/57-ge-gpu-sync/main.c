#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspthreadman.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGeGpuSync", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* sceGuSync must not return before the GE has written memory. One draw of
   blended full-screen sprites keeps the GPU busy well past the decoder's
   retirement (blending defeats hidden-surface removal), so a sync that
   only waits for decoding reads the CPU sentinel instead of the last
   sprite's color. */
#define LAYERS 250u
#define STRIDE 512u
#define PROBE_X 240u
#define PROBE_Y 136u
#define SENTINEL 0x1234u
#define ITERATIONS 3u

static const uint32_t colors[ITERATIONS] = {
  0xff0000ffu, 0xff00ff00u, 0xffff0000u
};
/* PSP 5650 keeps red in the low bits. */
static const uint16_t expected[ITERATIONS] = { 0x001fu, 0x07e0u, 0xf800u };

static int render(void *list, uint32_t layers, uint32_t final_color)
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
  return sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  volatile uint16_t *probe;
  uint32_t iteration;
  uint32_t hits = 0;
  int sync_ok = 1;

  printf("VitaMips GE GPU-completion sync probe\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  probe = (volatile uint16_t *)(0xA0000000u |
      ((uint32_t)(uintptr_t)sceGeEdramGetAddr() +
       2u * (PROBE_Y * STRIDE + PROBE_X)));
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);

  /* The test harness captures the first completed frame and holds the GXM
     lock for its multi-second ux0 write; any GE request in that window
     stalls past the Kermit timeout. Give it a cheap frame and let it
     finish before measuring. */
  render(list, 1u, 0xff808080u);
  for (iteration = 0; iteration < 240u; iteration++)
    sceDisplayWaitVblankStart();

  for (iteration = 0; iteration < ITERATIONS; iteration++) {
    unsigned int start;
    unsigned int elapsed;
    uint16_t value;
    int sync_result;
    *probe = SENTINEL;
    start = sceKernelGetSystemTimeLow();
    sync_result = render(list, LAYERS, colors[iteration]);
    value = *probe;
    elapsed = sceKernelGetSystemTimeLow() - start;
    if (sync_result != PSP_GE_LIST_DONE)
      sync_ok = 0;
    if (value == expected[iteration])
      hits++;
    printf("gpu-sync iter=%u got=%04x want=%04x sync=%d us=%u\n",
           (unsigned)iteration, value, expected[iteration], sync_result,
           elapsed);
  }
  printf("gpu-sync iters=%u hits=%u/%u layers=%u %s\n",
         (unsigned)ITERATIONS, (unsigned)hits, (unsigned)ITERATIONS,
         (unsigned)LAYERS,
         sync_ok && hits == ITERATIONS ? "PASS" : "FAIL");

  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
