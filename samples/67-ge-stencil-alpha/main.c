#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGeStencilAlpha", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* On a PSP framebuffer alpha IS the stencil. Whichever side writes it, the other
   side must read the value: draws, clears, destination-alpha blends, sampling the
   framebuffer as a texture, the CPU, and the formats with fewer alpha bits. */
#define STRIDE 512u
#define SECOND_OFFSET 0x100000u
#define BACK 0xff000000u

typedef struct {
  float u, v;
  float x, y, z;
} TexVertex;

static uint32_t failed;

static volatile uint32_t *frame32(void)
{
  return (volatile uint32_t *)(0xa0000000u |
      (uint32_t)(uintptr_t)sceGeEdramGetAddr());
}

static volatile uint16_t *frame16(void)
{
  return (volatile uint16_t *)(0xa0000000u |
      ((uint32_t)(uintptr_t)sceGeEdramGetAddr() + SECOND_OFFSET));
}

static void expect(const char *name, uint32_t got, uint32_t want)
{
  if (got != want)
    failed++;
  printf("stencil %s got=%08x want=%08x %s\n", name, (unsigned)got,
         (unsigned)want, got == want ? "ok" : "BAD");
}

static void sprite(float x, float y, uint32_t color)
{
  VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
  v[0] = (VitaMipsGeVertexBasic2D){color, x, y, 0.0f};
  v[1] = (VitaMipsGeVertexBasic2D){color, x + 16.0f, y + 16.0f, 0.0f};
  sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 2, NULL, v);
}

static void target(int format, uintptr_t offset)
{
  sceGuDrawBuffer(format, (void *)offset, STRIDE);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_BLEND);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_ALPHA_TEST);
  sceGuDisable(GU_STENCIL_TEST);
  sceGuPixelMask(0u);
  sceGuShadeModel(GU_SMOOTH);
}

/* A draw that replaces the stencil with ref and leaves colour to the vertex. */
static void write_stencil(float x, float y, int ref, uint32_t color)
{
  sceGuEnable(GU_STENCIL_TEST);
  sceGuStencilFunc(GU_ALWAYS, ref, 0xff);
  sceGuStencilOp(GU_REPLACE, GU_REPLACE, GU_REPLACE);
  sprite(x, y, color);
  sceGuDisable(GU_STENCIL_TEST);
}

static void run(void *list, int *sync)
{
  sceGuFinish();
  *sync |= sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  (void)list;
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  volatile uint32_t *fb;
  volatile uint16_t *fb16;
  int sync = PSP_GE_LIST_DONE;

  printf("VitaMips GE stencil alpha\n");
  if (sceGuInit() < 0) {
    sceKernelExitGame();
    return 1;
  }
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE,
                        PSP_DISPLAY_PIXEL_FORMAT_8888,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  fb = frame32();
  fb16 = frame16();

  /* Clear value reaches alpha; a stencil draw reaches alpha after the list. */
  sceGuStart(GU_DIRECT, list);
  target(GU_PSM_8888, 0);
  sceGuClearColor(BACK);
  sceGuClearStencil(0x55);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT);
  write_stencil(10.0f, 10.0f, 0xa7, 0xff00ff00u);
  run(list, &sync);
  expect("clear-to-alpha", fb[100u * STRIDE + 100u] >> 24, 0x55u);
  expect("draw-to-alpha", fb[18u * STRIDE + 18u], 0xa700ff00u);

  /* A plain draw over stencil leaves alpha alone. */
  sceGuStart(GU_DIRECT, list);
  target(GU_PSM_8888, 0);
  sprite(10.0f, 10.0f, 0x10ff0000u);
  run(list, &sync);
  expect("plain-draw-keeps-alpha", fb[18u * STRIDE + 18u], 0xa7ff0000u);

  /* The CPU writes alpha, and a stencil test reads it in the next list. */
  fb[50u * STRIDE + 50u] = 0x80000000u;
  fb[50u * STRIDE + 70u] = 0x40000000u;
  sceGuStart(GU_DIRECT, list);
  target(GU_PSM_8888, 0);
  sceGuEnable(GU_STENCIL_TEST);
  sceGuStencilFunc(GU_EQUAL, 0x80, 0xff);
  sceGuStencilOp(GU_KEEP, GU_KEEP, GU_KEEP);
  sprite(42.0f, 42.0f, 0xff0000ffu);
  sprite(62.0f, 42.0f, 0xff0000ffu);
  sceGuDisable(GU_STENCIL_TEST);
  run(list, &sync);
  expect("cpu-alpha-passes", fb[50u * STRIDE + 50u] & 0xffffffu, 0x0000ffu);
  expect("cpu-alpha-rejects", fb[50u * STRIDE + 70u] & 0xffffffu, 0u);

  /* Every value survives the load and the way back. */
  {
    uint32_t value;
    uint32_t good = 0u;
    for (value = 0u; value < 256u; value++)
      fb[70u * STRIDE + value] = value << 24;
    sceGuStart(GU_DIRECT, list);
    target(GU_PSM_8888, 0);
    sceGuEnable(GU_STENCIL_TEST);
    sceGuStencilOp(GU_KEEP, GU_KEEP, GU_KEEP);
    for (value = 0u; value < 256u; value++) {
      VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
      v[0] = (VitaMipsGeVertexBasic2D){0xff0000ffu, (float)value, 70.0f, 0.0f};
      v[1] = (VitaMipsGeVertexBasic2D){0xff0000ffu, (float)value + 1.0f, 71.0f, 0.0f};
      sceGuStencilFunc(GU_EQUAL, (int)value, 0xff);
      sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                     2, NULL, v);
    }
    sceGuDisable(GU_STENCIL_TEST);
    run(list, &sync);
    for (value = 0u; value < 256u; value++)
      if (fb[70u * STRIDE + value] == ((value << 24) | 0x0000ffu))
        good++;
    expect("all-values-round-trip", good, 256u);
  }

  /* Destination alpha in a blend reads the stencil written just before it, in
     the same list, and the blend's own draw keeps it. */
  sceGuStart(GU_DIRECT, list);
  target(GU_PSM_8888, 0);
  write_stencil(90.0f, 10.0f, 0x80, 0xff000000u);
  sceGuEnable(GU_BLEND);
  sceGuBlendFunc(GU_ADD, GU_DST_ALPHA, GU_FIX, 0u, 0u);
  sprite(90.0f, 10.0f, 0xffffffffu);
  sceGuDisable(GU_BLEND);
  run(list, &sync);
  {
    uint32_t pixel = fb[18u * STRIDE + 98u];
    uint32_t channel = pixel & 0xffu;
    expect("blend-reads-stencil", channel >= 0x7eu && channel <= 0x82u ? 1u : 0u,
           1u);
    expect("blend-keeps-stencil", pixel >> 24, 0x80u);
  }

  /* The framebuffer as a texture carries the stencil as alpha. */
  sceGuStart(GU_DIRECT, list);
  target(GU_PSM_8888, 0);
  write_stencil(120.0f, 10.0f, 0x90, 0xff00ffffu);
  write_stencil(120.0f, 40.0f, 0x10, 0xff00ffffu);
  sceGuTexMode(GU_PSM_8888, 0, 0, GU_FALSE);
  sceGuTexImage(0, 512, 512, STRIDE, sceGeEdramGetAddr());
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuEnable(GU_TEXTURE_2D);
  sceGuEnable(GU_ALPHA_TEST);
  sceGuAlphaFunc(GU_GREATER, 0x40, 0xff);
  {
    TexVertex *v = sceGuGetMemory(4u * sizeof(*v));
    v[0] = (TexVertex){120.0f, 10.0f, 150.0f, 10.0f, 0.0f};
    v[1] = (TexVertex){136.0f, 26.0f, 166.0f, 26.0f, 0.0f};
    v[2] = (TexVertex){120.0f, 40.0f, 150.0f, 40.0f, 0.0f};
    v[3] = (TexVertex){136.0f, 56.0f, 166.0f, 56.0f, 0.0f};
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF |
                   GU_TRANSFORM_2D, 4, NULL, v);
  }
  sceGuDisable(GU_ALPHA_TEST);
  sceGuDisable(GU_TEXTURE_2D);
  run(list, &sync);
  expect("texture-alpha-high", fb[18u * STRIDE + 158u] & 0xffffffu, 0x00ffffu);
  expect("texture-alpha-low", fb[48u * STRIDE + 158u] & 0xffffffu, 0u);

  /* The pixel mask covers the stencil bits. */
  sceGuStart(GU_DIRECT, list);
  target(GU_PSM_8888, 0);
  write_stencil(180.0f, 10.0f, 0xf0, 0xff000000u);
  sceGuPixelMask(0xf0000000u);
  write_stencil(180.0f, 10.0f, 0x0f, 0xff000000u);
  sceGuPixelMask(0u);
  run(list, &sync);
  expect("mask-protects-bits", fb[18u * STRIDE + 188u] >> 24, 0xffu);

  /* Fewer alpha bits: 5551 keeps the top bit and reads as 0 or 255; 4444 keeps
     the top nibble and reads it doubled. */
  sceGuStart(GU_DIRECT, list);
  target(GU_PSM_5551, SECOND_OFFSET);
  sceGuClearColor(0u);
  sceGuClearStencil(0u);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT);
  write_stencil(10.0f, 10.0f, 0x81, 0xff0000ffu);
  sceGuEnable(GU_STENCIL_TEST);
  sceGuStencilFunc(GU_EQUAL, 0xff, 0xff);
  sceGuStencilOp(GU_KEEP, GU_KEEP, GU_KEEP);
  sprite(10.0f, 10.0f, 0xff00ff00u);
  sceGuDisable(GU_STENCIL_TEST);
  run(list, &sync);
  expect("5551-bit", fb16[18u * STRIDE + 18u], 0x83e0u);

  sceGuStart(GU_DIRECT, list);
  target(GU_PSM_4444, SECOND_OFFSET);
  sceGuClearColor(0u);
  sceGuClearStencil(0u);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT);
  write_stencil(10.0f, 10.0f, 0xa7, 0xff0000ffu);
  sceGuEnable(GU_STENCIL_TEST);
  sceGuStencilFunc(GU_EQUAL, 0xaa, 0xff);
  sceGuStencilOp(GU_KEEP, GU_KEEP, GU_KEEP);
  sprite(10.0f, 10.0f, 0xff00ff00u);
  sceGuDisable(GU_STENCIL_TEST);
  run(list, &sync);
  expect("4444-nibble", fb16[18u * STRIDE + 18u], 0xa0f0u);

  /* INCR and DECR step the stored bits: 5551 saturates to 255 and to 0, and 4444
     steps by a nibble. PPSSPP measured every function and op (exp120). */
  {
    static const struct { int format; int op; uint16_t want; uint16_t keep; const char *name; }
    steps[] = {
      {GU_PSM_5551, GU_INCR, 0x8000u, 0x8000u, "5551-incr"},
      {GU_PSM_5551, GU_DECR, 0x0000u, 0x8000u, "5551-decr"},
      {GU_PSM_4444, GU_INCR, 0x1000u, 0xf000u, "4444-incr"},
      {GU_PSM_4444, GU_INCR, 0x2000u, 0xf000u, "4444-incr-again"},
      {GU_PSM_4444, GU_DECR, 0x1000u, 0xf000u, "4444-decr"},
    };
    uint32_t step;
    int last = -1;
    for (step = 0u; step < sizeof(steps) / sizeof(steps[0]); step++) {
      sceGuStart(GU_DIRECT, list);
      target(steps[step].format, SECOND_OFFSET);
      if (steps[step].format != last) {
        sceGuClearColor(0u);
        sceGuClearStencil(0u);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT);
        last = steps[step].format;
      }
      sceGuEnable(GU_STENCIL_TEST);
      sceGuStencilFunc(GU_ALWAYS, 0, 0xff);
      sceGuStencilOp(steps[step].op, steps[step].op, steps[step].op);
      sprite(10.0f, 10.0f, 0xff000000u);
      sceGuDisable(GU_STENCIL_TEST);
      run(list, &sync);
      expect(steps[step].name, fb16[18u * STRIDE + 18u] & steps[step].keep,
             steps[step].want);
    }
  }

  /* 5650 has no stencil: it reads zero and writes go nowhere. */
  sceGuStart(GU_DIRECT, list);
  target(GU_PSM_5650, SECOND_OFFSET);
  sceGuClearColor(0u);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  write_stencil(10.0f, 10.0f, 0x55, 0xff0000ffu);
  sceGuEnable(GU_STENCIL_TEST);
  sceGuStencilFunc(GU_EQUAL, 0x55, 0xff);
  sceGuStencilOp(GU_KEEP, GU_KEEP, GU_KEEP);
  sprite(10.0f, 10.0f, 0xff00ff00u);
  sceGuStencilFunc(GU_EQUAL, 0, 0xff);
  sprite(40.0f, 10.0f, 0xff00ff00u);
  sceGuDisable(GU_STENCIL_TEST);
  run(list, &sync);
  expect("5650-write-dropped", fb16[18u * STRIDE + 18u], 0x001fu);
  expect("5650-reads-zero", fb16[18u * STRIDE + 48u], 0x07e0u);

  /* What a game pays when every list touches stencil: the plane loads from
     alpha at the start and copies back at the end. */
  {
    uint32_t round;
    uint32_t total = 0u;
    for (round = 0u; round < 8u; round++) {
      uint32_t start = sceKernelGetSystemTimeLow();
      sceGuStart(GU_DIRECT, list);
      target(GU_PSM_8888, 0);
      write_stencil(10.0f, 10.0f, (int)round, 0xff000000u);
      run(list, &sync);
      total += sceKernelGetSystemTimeLow() - start;
    }
    printf("stencil list with load and copy-back: %u us\n",
           (unsigned)(total / 8u));
    for (round = 0u, total = 0u; round < 8u; round++) {
      uint32_t start = sceKernelGetSystemTimeLow();
      sceGuStart(GU_DIRECT, list);
      target(GU_PSM_8888, 0);
      sprite(10.0f, 10.0f, 0xff000000u);
      run(list, &sync);
      total += sceKernelGetSystemTimeLow() - start;
    }
    printf("plain list for comparison: %u us\n", (unsigned)(total / 8u));
    /* The usual frame: a stencil clear at the start means nothing has to load. */
    for (round = 0u, total = 0u; round < 8u; round++) {
      uint32_t start = sceKernelGetSystemTimeLow();
      sceGuStart(GU_DIRECT, list);
      target(GU_PSM_8888, 0);
      sceGuClearStencil(0);
      sceGuClear(GU_STENCIL_BUFFER_BIT);
      write_stencil(10.0f, 10.0f, (int)round, 0xff000000u);
      run(list, &sync);
      total += sceKernelGetSystemTimeLow() - start;
    }
    printf("stencil list after a clear: %u us\n", (unsigned)(total / 8u));
  }

  /* The same costs on the 960x544 extended surface. */
  {
    uint32_t mode;
    for (mode = 0u; mode < 3u; mode++) {
      uint32_t round;
      uint32_t total = 0u;
      for (round = 0u; round < 8u; round++) {
        uint32_t start;
        start = sceKernelGetSystemTimeLow();
        sceGuStart(GU_DIRECT, list);
        sceGuDrawBuffer(GU_PSM_8888, (void *)0, 960);
        sceGuOffset(2048 - 480, 2048 - 272);
        sceGuViewport(2048, 2048, 960, 544);
        sceGuScissor(0, 0, 960, 544);
        sceGuEnable(GU_SCISSOR_TEST);
        sceGuDisable(GU_DEPTH_TEST);
        /* sceGuClear stops at 480x272, so the whole surface takes a clear sprite. */
        if (mode == 1u) {
          VitaMipsGeVertexClear2D *v = sceGuGetMemory(2u * sizeof(*v));
          v[0] = (VitaMipsGeVertexClear2D){0u, 0u, 0u, 0u, 0u};
          v[1] = (VitaMipsGeVertexClear2D){0u, 960u, 544u, 0u, 0u};
          sceGuSendCommandi(0xd3, 1 | (2 << 8));
          sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT |
                         GU_TRANSFORM_2D, 2, NULL, v);
          sceGuSendCommandi(0xd3, 0);
        }
        if (mode == 2u)
          sprite(10.0f, 10.0f, 0xff000000u);
        else
          write_stencil(10.0f, 10.0f, (int)round, 0xff000000u);
        run(list, &sync);
        total += sceKernelGetSystemTimeLow() - start;
      }
      printf("960x544 %s: %u us\n", mode == 0u ? "stencil list with load" :
             mode == 1u ? "stencil list after a clear" : "plain list",
             (unsigned)(total / 8u));
    }
  }

  printf("stencil-alpha failed=%u sync=%d %s\n", (unsigned)failed, sync,
         failed == 0u && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
