#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGeFlowTransfer", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* Everything the GE does besides drawing vertices from memory: block transfers
   in draw order, immediate vertices, curves, bounding boxes with their branch,
   signal-driven flow, PAUSE, contexts and state queries. */
#define STRIDE 512u
#define BACK 0x00404040u

static uint32_t failed;
static volatile int signals;

static uint32_t read_pixel(uint32_t x, uint32_t y)
{
  return ((volatile uint32_t *)(0xa0000000u |
      (uint32_t)(uintptr_t)sceGeEdramGetAddr()))[y * STRIDE + x] & 0x00ffffffu;
}

static void expect(const char *name, uint32_t x, uint32_t y, uint32_t want)
{
  uint32_t got = read_pixel(x, y);
  if (got != want)
    failed++;
  printf("flow %s (%u,%u) got=%06x want=%06x %s\n", name, (unsigned)x,
         (unsigned)y, (unsigned)got, (unsigned)want, got == want ? "ok" : "BAD");
}

static void flat_sprite(float x, float y, uint32_t color)
{
  VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
  v[0] = (VitaMipsGeVertexBasic2D){color, x, y, 0.0f};
  v[1] = (VitaMipsGeVertexBasic2D){color, x + 16.0f, y + 16.0f, 0.0f};
  sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 2, NULL, v);
}

static const float identity[16] = {
  1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
  0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
};

static void on_signal(int id)
{
  (void)id;
  signals++;
}

static uint32_t words[64] __attribute__((aligned(64)));
static PspGeContext context __attribute__((aligned(64)));
static uint32_t pixels[32 * 32] __attribute__((aligned(64)));
/* Called lists live in the arena too: libpspgu makes a list's address uncached. */
#define LEVEL_ONE ((void *)(uintptr_t)(VITAMIPS_GE_LIST_ARENA_ADDR + 0x60000u))
#define LEVEL_TWO ((void *)(uintptr_t)(VITAMIPS_GE_LIST_ARENA_ADDR + 0x61000u))
#define LEVEL_THREE ((void *)(uintptr_t)(VITAMIPS_GE_LIST_ARENA_ADDR + 0x62000u))

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  void *edram;
  uint32_t index;
  int sync;

  printf("VitaMips GE flow and transfer\n");
  if (sceGuInit() < 0) {
    sceKernelExitGame();
    return 1;
  }
  edram = sceGeEdramGetAddr();
  sceDisplaySetFrameBuf(edram, STRIDE, PSP_DISPLAY_PIXEL_FORMAT_8888,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  sceGuSetCallback(GU_CALLBACK_SIGNAL, on_signal);
  for (index = 0; index < 32u * 32u; index++)
    pixels[index] = 0xff00ff00u;
  sceKernelDcacheWritebackRange(pixels, sizeof(pixels));

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, STRIDE);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuShadeModel(GU_SMOOTH);
  sceGuClearColor(BACK);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)identity);

  /* Transfer in list order: the blue sprite must exist before the copy reads it,
     and memory to screen must land under the later draw. */
  flat_sprite(10.0f, 10.0f, 0xffff0000u);
  sceGuCopyImage(GU_PSM_8888, 10, 10, 16, 16, STRIDE, edram, 40, 10, STRIDE,
                 edram);
  sceGuCopyImage(GU_PSM_8888, 0, 0, 32, 32, 32, pixels, 70, 10, STRIDE, edram);
  flat_sprite(70.0f, 10.0f, 0xff0000ffu);

  /* A copy onto itself, a few rows down: the GE walks rows from the top, so it
     rereads what it just wrote and the first colour runs all the way down. */
  flat_sprite(300.0f, 10.0f, 0xff00ff00u);
  flat_sprite(300.0f, 14.0f, 0xffff0000u);
  sceGuCopyImage(GU_PSM_8888, 300, 10, 16, 12, STRIDE, edram, 300, 14, STRIDE,
                 edram);
  /* And a copy beside itself within one surface, whose bytes interleave but
     whose rectangles do not touch. */
  flat_sprite(330.0f, 10.0f, 0xffffffffu);
  sceGuCopyImage(GU_PSM_8888, 330, 10, 16, 16, STRIDE, edram, 350, 12, STRIDE,
                 edram);

  /* Immediate vertices: through mode, 0x8000 origin, 1/16 pixel units. Two sprite
     corners, the second continuing the primitive with prim 7. */
  sceGuSendCommandi(0x12, 0x00800000);
  sceGuSendCommandi(0xf0, 0x8000 + 130 * 16);
  sceGuSendCommandi(0xf1, 0x8000 + 10 * 16);
  sceGuSendCommandi(0xf2, 0);
  sceGuSendCommandi(0xf6, 0x00ff00ff);
  sceGuSendCommandi(0xf7, (6 << 8) | 0xff);
  sceGuSendCommandi(0xf0, 0x8000 + 146 * 16);
  sceGuSendCommandi(0xf1, 0x8000 + 26 * 16);
  sceGuSendCommandi(0xf7, (7 << 8) | 0xff);

  /* A flat Bezier patch with 4x4 tessellation, spanning clip x -0.5..-0.2. */
  {
    static float patch[16 * 3] __attribute__((aligned(16)));
    static float spline[16 * 3] __attribute__((aligned(16)));
    uint32_t r;
    uint32_t c;
    for (r = 0; r < 4u; r++)
      for (c = 0; c < 4u; c++) {
        patch[(r * 4u + c) * 3u + 0u] = -0.5f + 0.1f * (float)c;
        patch[(r * 4u + c) * 3u + 1u] = 0.2f - 0.1f * (float)r;
        patch[(r * 4u + c) * 3u + 2u] = 0.0f;
      }
    sceKernelDcacheWritebackRange(patch, sizeof(patch));
    sceGuColor(0xff00ffffu);
    sceGuPatchDivide(4, 4);
    sceGuPatchFrontFace(GU_CCW);
    sceGuPatchDivide(4, 4);
    sceGuDrawBezier(GU_VERTEX_32BITF, 4, 4, NULL, patch);
    /* And a spline with open edges over clip x 0.2..0.5. */
    for (r = 0; r < 4u; r++)
      for (c = 0; c < 4u; c++) {
        spline[(r * 4u + c) * 3u + 0u] = 0.2f + 0.1f * (float)c;
        spline[(r * 4u + c) * 3u + 1u] = 0.2f - 0.1f * (float)r;
        spline[(r * 4u + c) * 3u + 2u] = 0.0f;
      }
    sceKernelDcacheWritebackRange(spline, sizeof(spline));
    sceGuColor(0xffffffffu);
    sceGuDrawSpline(GU_VERTEX_32BITF, 4, 4, 3, 3, NULL, spline);
  }

  /* Bounding box: BJUMP skips the magenta draw when the box is off screen, then
     a box on screen must not skip the white one. */
  {
    static float outside[8 * 3] __attribute__((aligned(16)));
    static float inside[8 * 3] __attribute__((aligned(16)));
    for (index = 0; index < 8u; index++) {
      outside[index * 3u + 0u] = 3.0f;
      outside[index * 3u + 1u] = 0.0f;
      inside[index * 3u + 0u] = 0.0f;
      inside[index * 3u + 1u] = 0.0f;
    }
    sceKernelDcacheWritebackRange(outside, sizeof(outside));
    sceKernelDcacheWritebackRange(inside, sizeof(inside));
    /* sceGuGetMemory publishes the list, so it cannot run inside an object:
       the GE would reach a BJUMP still waiting for sceGuEndObject. */
    {
      VitaMipsGeVertexBasic2D *hidden = sceGuGetMemory(2u * sizeof(*hidden));
      VitaMipsGeVertexBasic2D *shown = sceGuGetMemory(2u * sizeof(*shown));
      hidden[0] = (VitaMipsGeVertexBasic2D){0xffff00ffu, 160.0f, 10.0f, 0.0f};
      hidden[1] = (VitaMipsGeVertexBasic2D){0xffff00ffu, 176.0f, 26.0f, 0.0f};
      shown[0] = (VitaMipsGeVertexBasic2D){0xffffffffu, 190.0f, 10.0f, 0.0f};
      shown[1] = (VitaMipsGeVertexBasic2D){0xffffffffu, 206.0f, 26.0f, 0.0f};
      sceGuBeginObject(GU_VERTEX_32BITF, 8, NULL, outside);
      sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF |
                     GU_TRANSFORM_2D, 2, NULL, hidden);
      sceGuEndObject();
      sceGuBeginObject(GU_VERTEX_32BITF, 8, NULL, inside);
      sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF |
                     GU_TRANSFORM_2D, 2, NULL, shown);
      sceGuEndObject();
    }
  }

  /* SIGNAL flow: the software stack handles CALL, and RET comes back here. */
  {
    uint32_t *callee = (uint32_t *)(0x48900000u);
    uint32_t address = 0x08900000u;
    VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (VitaMipsGeVertexBasic2D){0xff00ff00u, 220.0f, 10.0f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){0xff00ff00u, 236.0f, 26.0f, 0.0f};
    callee[0] = (0x10u << 24) | (((uint32_t)(uintptr_t)v >> 8) & 0xf0000u);
    callee[1] = (0x01u << 24) | ((uint32_t)(uintptr_t)v & 0xffffffu);
    callee[2] = (0x12u << 24) | (GU_COLOR_8888 | GU_VERTEX_32BITF |
                                 GU_TRANSFORM_2D);
    callee[3] = (0x04u << 24) | (6u << 16) | 2u;
    callee[4] = (0x0eu << 24) | (VITAMIPS_GE_SIGNAL_RET << 16);
    callee[5] = 0x0cu << 24;
    sceGuSendCommandi(0x0e, (VITAMIPS_GE_SIGNAL_CALL << 16) | (address >> 16));
    sceGuSendCommandi(0x0c, address & 0xffffu);
  }
  flat_sprite(250.0f, 10.0f, 0xff00ffffu);
  sceGuFinish();
  sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

  expect("copy-in-order", 48, 18, 0xff0000u);
  expect("copy-memory-under-draw", 90, 18, 0x00ff00u);
  expect("draw-over-copy", 78, 18, 0x0000ffu);
  expect("copy-overlap-runs-down", 308, 24, 0x00ff00u);
  expect("copy-beside-itself", 358, 20, 0xffffffu);
  expect("immediate-sprite", 138, 18, 0xff00ffu);
  /* Patch x: 240 + 240 * -0.35 = 156; y: 136 - 136 * 0.05 = 129. */
  expect("bezier", 156, 129, 0x00ffffu);
  expect("spline", 324, 129, 0xffffffu);
  expect("bbox-culled", 168, 18, BACK);
  expect("bbox-kept", 198, 18, 0xffffffu);
  expect("signal-call", 228, 18, 0x00ff00u);
  expect("after-signal-ret", 258, 18, 0x00ffffu);

  /* The GE has two return registers: the third CALL does nothing and its list
     carries on, as does a RET with nothing to return to. */
  sceGuStart(GU_CALL, LEVEL_THREE);
  flat_sprite(10.0f, 200.0f, 0xff0000ffu);
  sceGuFinish();
  sceGuStart(GU_CALL, LEVEL_TWO);
  sceGuCallList(LEVEL_THREE);
  flat_sprite(40.0f, 200.0f, 0xff00ff00u);
  sceGuFinish();
  sceGuStart(GU_CALL, LEVEL_ONE);
  sceGuCallList(LEVEL_TWO);
  sceGuFinish();
  sceKernelDcacheWritebackAll();
  sceGuStart(GU_DIRECT, list);
  sceGuCallList(LEVEL_ONE);
  sceGuSendCommandi(0x0b, 0);
  flat_sprite(70.0f, 200.0f, 0xffff0000u);
  /* Inline data whose words look like END, behind a JUMP as sceGuGetMemory puts it.
     A list with no stall must not stop at it. */
  sceGuFinish();
  sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  sceGuStart(GU_SEND, list);
  {
    uint32_t *data = sceGuGetMemory(4u * sizeof(*data));
    data[0] = data[1] = data[2] = data[3] = 0x0c0c0c0cu;
  }
  flat_sprite(190.0f, 200.0f, 0xff00ff00u);
  sceGuFinish();
  sceKernelDcacheWritebackAll();
  {
    sceGuSendList(GU_TAIL, list, NULL);
    if (sceGeDrawSync(0) != PSP_GE_LIST_DONE)
      failed++;
  }
  expect("end-in-inline-data", 198, 208, 0x00ff00u);
  sceGuStart(GU_DIRECT, list);
  /* eDRAM through the mirrors the GE's pointers can carry: as a target, as a
     texture and as a transfer. A PSP reorders that transfer into its depth layout, where
     this SDK keeps depth linear and so reads it back in place; see docs/ge.md. */
  sceGuDrawBuffer(GU_PSM_8888, (void *)0x04200000u, STRIDE);
  flat_sprite(100.0f, 200.0f, 0xffffff00u);
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, STRIDE);
  sceGuCopyImage(GU_PSM_8888, 0, 0, 16, 16, 32, pixels, 130, 200, STRIDE,
                 (void *)0x04600000u);
  sceGuTexMode(GU_PSM_8888, 0, 0, GU_FALSE);
  sceGuTexImage(0, 512, 256, STRIDE, (void *)(0x44400000u + 200u * STRIDE * 4u));
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuEnable(GU_TEXTURE_2D);
  {
    struct { float u, v, x, y, z; } *v = sceGuGetMemory(2u * sizeof(*v));
    v[0].u = 100.0f;
    v[0].v = 0.0f;
    v[0].x = 160.0f;
    v[0].y = 200.0f;
    v[0].z = 0.0f;
    v[1].u = 116.0f;
    v[1].v = 16.0f;
    v[1].x = 176.0f;
    v[1].y = 216.0f;
    v[1].z = 0.0f;
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF |
                   GU_TRANSFORM_2D, 2, NULL, v);
  }
  sceGuDisable(GU_TEXTURE_2D);
  /* A row shifted right by one pixel over 24: the second group of blocks reads the
     slots the first left behind. */
  {
    volatile uint32_t *row = (volatile uint32_t *)(0xa0000000u |
        (uint32_t)(uintptr_t)edram);
    for (index = 0u; index < 40u; index++)
      row[230u * STRIDE + index] = index;
    sceGuCopyImage(GU_PSM_8888, 8, 230, 24, 1, STRIDE, edram, 9, 230, STRIDE, edram);
  }
  sceGuFinish();
  sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  expect("third-call-skipped", 18, 208, BACK);
  expect("second-call-runs", 48, 208, 0x00ff00u);
  expect("bare-ret-continues", 78, 208, 0xff0000u);
  expect("mirror-target", 108, 208, 0xffff00u);
  expect("mirror-transfer", 138, 208, pixels[8u * 32u + 8u] & 0x00ffffffu);
  expect("mirror-texture", 168, 208, 0xffff00u);
  expect("overlap-forward", 24, 230, 23u);
  expect("overlap-stale-copy", 25, 230, 23u);
  expect("overlap-stale-first", 26, 230, 8u);
  expect("overlap-stale-last", 28, 230, 10u);
  expect("overlap-after-slots", 29, 230, 28u);
  expect("overlap-end", 32, 230, 31u);
  expect("overlap-untouched", 33, 230, 33u);
  {
    int first = sceGeEdramSetAddrTranslation(0x200);
    int second = sceGeEdramSetAddrTranslation(0x400);
    int invalid = sceGeEdramSetAddrTranslation(0x300);
    if (first != 0x400 || second != 0x200 || invalid != (int)0x800001feu)
      failed++;
    printf("flow edram translation=%x,%x invalid=%x\n", first, second, (unsigned)invalid);
  }

  /* State queries against what the list just set. */
  {
    uint32_t matrix[16];
    int cull = (int)(sceGeGetCmd(0x12) >> 24);
    int stack = sceGeGetStack(-1, 0);
    if (cull != 0x12)
      failed++;
    /* The GE's 24-bit registers, as gpu/ge/get shows: 1.0f without its low byte. */
    if (sceGeGetMtx(PSP_GE_MATRIX_VIEW, (float *)matrix) != 0 || matrix[0] != 0x3f8000u ||
        matrix[1] != 0u)
      failed++;
    if (stack != 0)
      failed++;
    printf("flow queries cmd=%02x view0=%x stack=%d\n", cull, (unsigned)matrix[0], stack);
  }

  /* A context brings back registers and matrices after the state changes. */
  {
    uint32_t matrix[16];
    ScePspFMatrix4 moved;
    memcpy(&moved, identity, sizeof(moved));
    moved.x.x = 2.0f;
    if (sceGeSaveContext(&context) != 0)
      failed++;
    sceGuStart(GU_DIRECT, list);
    sceGuSetMatrix(GU_VIEW, &moved);
    sceGuFinish();
    sync |= sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    sceGeGetMtx(PSP_GE_MATRIX_VIEW, (float *)matrix);
    if (matrix[0] != 0x400000u)
      failed++;
    if (sceGeRestoreContext(&context) != 0)
      failed++;
    sceGeGetMtx(PSP_GE_MATRIX_VIEW, (float *)matrix);
    if (matrix[0] != 0x3f8000u)
      failed++;
    printf("flow context restored view0=%x\n", (unsigned)matrix[0]);
  }

  /* A PAUSE takes effect at the next FINISH: its handler runs there and the list waits for
     sceGeContinue, then runs to the FINISH after. Measured on Sony's path, in ge-prx. */
  {
    volatile uint32_t *raw = (volatile uint32_t *)
        ((uint32_t)(VITAMIPS_GE_LIST_ARENA_ADDR + 0x1000u) | 0x40000000u);
    PspGeCallbackData callback;
    int callback_id;
    int queue;
    int before;
    memset(&callback, 0, sizeof(callback));
    callback.signal_func = (PspGeCallback)on_signal;
    callback_id = sceGeSetCallback(&callback);
    raw[0] = (0x0eu << 24) | (VITAMIPS_GE_SIGNAL_PAUSE << 16) | 0x42u;
    raw[1] = 0x0cu << 24;
    raw[2] = 0x0fu << 24;
    raw[3] = 0x0cu << 24;
    raw[4] = 0x0fu << 24;
    raw[5] = 0x0cu << 24;
    signals = 0;
    queue = sceGeListEnQueue((const void *)raw, 0, callback_id, 0);
    sceKernelDelayThread(50000);
    before = sceGeListSync(queue, 1);
    printf("flow pause queue=%d state=%d signals=%d\n", queue, before, signals);
    if (signals != 1 || before != 4)
      failed++;
    before = sceGeContinue();
    if (before != 0)
      failed++;
    printf("flow pause continue=%d\n", before);
    before = sceGeListSync(queue, 0);
    if (before != PSP_GE_LIST_DONE)
      failed++;
    printf("flow pause done=%d\n", before);
    sceGeUnsetCallback(callback_id);
  }
  (void)words;

  printf("flow-transfer failed=%u sync=%d %s\n", (unsigned)failed, sync,
         failed == 0u && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
