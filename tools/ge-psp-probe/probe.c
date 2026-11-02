#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("VitaMipsGeProbe", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(1024);

/* What Sony's path does under Adrenaline. Every line goes straight to the file, so a
   crash in a later step keeps the earlier answers. */
int probeGeEdramGetHwSize(void);

static SceUID g_log = -1;
static uint32_t g_list[256 * 1024] __attribute__((aligned(64)));

static int probe_printf(const char *format, ...)
{
  char line[256];
  va_list args;
  int length;
  va_start(args, format);
  length = vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  if (g_log >= 0 && length > 0)
    sceIoWrite(g_log, line, (size_t)length);
  return length;
}

#define printf probe_printf
#include "sample68.inc"
#undef printf

typedef struct {
  uint32_t color;
  float x, y, z;
} Vertex;

static volatile uint16_t *vram16(uint32_t window, uint32_t offset)
{
  return (volatile uint16_t *)(0x40000000u | window | offset);
}

static void gu_begin(void)
{
  sceGuStart(GU_DIRECT, g_list);
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, 512);
  sceGuDepthBuffer((void *)0x88000, 512);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuDepthRange(65535, 0);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_BLEND);
  sceGuDisable(GU_LIGHTING);
  sceGuShadeModel(GU_SMOOTH);
}

static void gu_end(void)
{
  sceGuFinish();
  sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
}

/* The GE's depth layout as PPSSPP measured it, for comparing against memory. */
static uint32_t stored_offset(uint32_t offset, uint32_t translation, int color32)
{
  uint32_t mask = 0u;
  int shift = 0;
  uint32_t xor_bits;
  uint32_t field;
  int top = 0;
  xor_bits = translation ? (translation << 3) | 0x40u : 0x600u;
  if (translation == 0u) {
    if (color32) {
      mask = 0x600u;
      shift = 1;
    }
  } else {
    while ((2u << top) <= translation)
      top++;
    if (color32 && top - 5 > 1) {
      mask = ((1u << (top - 5)) - 1u) << 5;
      shift = top - 5 - 1;
    }
  }
  field = offset & mask;
  return ((offset & ~mask) | (((field << 1) | (field >> shift)) & mask)) ^ xor_bits;
}

static void probe_depth_layout(void)
{
  static const uint32_t points[][2] = {{100u, 40u}, {37u, 91u}, {411u, 201u}};
  uint32_t index;
  gu_begin();
  sceGuClearDepth(0);
  sceGuClearColor(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
  sceGuEnable(GU_DEPTH_TEST);
  sceGuDepthFunc(GU_ALWAYS);
  sceGuDepthMask(GU_FALSE);
  for (index = 0u; index < 3u; index++) {
    Vertex *v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (Vertex){0xffffffffu, (float)points[index][0], (float)points[index][1],
                    (float)(0x1230u + index)};
    v[1] = (Vertex){0xffffffffu, (float)points[index][0] + 1.0f,
                    (float)points[index][1] + 1.0f, (float)(0x1230u + index)};
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2,
                   NULL, v);
  }
  sceGuDisable(GU_DEPTH_TEST);
  gu_end();
  for (index = 0u; index < 3u; index++) {
    uint32_t linear = 0x88000u + (points[index][1] * 512u + points[index][0]) * 2u;
    uint32_t stored = stored_offset(linear, 0x400u, 1);
    probe_printf("depth point=%u want=%04x linear=%05x plain=%04x stored_at=%05x "
                 "raw_at_stored=%04x m42=%04x m44=%04x m46=%04x\n",
                 (unsigned)index, (unsigned)(0x1230u + index), (unsigned)linear,
                 (unsigned)*vram16(0x04000000u, linear), (unsigned)stored,
                 (unsigned)*vram16(0x04000000u, stored),
                 (unsigned)*vram16(0x04200000u, linear),
                 (unsigned)*vram16(0x04400000u, linear),
                 (unsigned)*vram16(0x04600000u, linear));
  }
}

/* PCE, the patch's facing and the control points' winding, with culling on and off. */
static void probe_pce(void)
{
  static Vertex forward[16] __attribute__((aligned(16)));
  static Vertex reversed[16] __attribute__((aligned(16)));
  static const float identity[16] = {
    1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
  };
  uint32_t cell = 0u;
  int cull;
  int pce;
  int facing;
  int winding;
  gu_begin();
  sceGuClearColor(0);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)identity);
  sceGuPatchDivide(4, 4);
  for (cull = 0; cull < 2; cull++)
    for (pce = 0; pce < 2; pce++)
      for (facing = 0; facing < 2; facing++)
        for (winding = 0; winding < 2; winding++) {
          Vertex *points = winding ? reversed : forward;
          float left = -0.9f + (float)(cell % 8u) * 0.22f;
          float top = 0.8f - (float)(cell / 8u) * 0.4f;
          uint32_t x;
          uint32_t y;
          Vertex *mine = sceGuGetMemory(16u * sizeof(*mine));
          (void)points;
          for (y = 0u; y < 4u; y++)
            for (x = 0u; x < 4u; x++) {
              uint32_t column = winding ? 3u - x : x;
              mine[y * 4u + x] = (Vertex){0xffffffffu,
                  left + (float)column * 0.05f, top - (float)y * 0.05f, 0.0f};
            }
          if (cull)
            sceGuEnable(GU_CULL_FACE);
          else
            sceGuDisable(GU_CULL_FACE);
          sceGuFrontFace(GU_CW);
          sceGuSendCommandi(0x26, pce);
          sceGuPatchFrontFace((unsigned)facing);
          sceGuDrawBezier(GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 4, 4, NULL,
                          mine);
          cell++;
        }
  sceGuSendCommandi(0x26, 0);
  sceGuDisable(GU_CULL_FACE);
  gu_end();
  cell = 0u;
  for (cull = 0; cull < 2; cull++)
    for (pce = 0; pce < 2; pce++)
      for (facing = 0; facing < 2; facing++)
        for (winding = 0; winding < 2; winding++) {
          float left = -0.9f + (float)(cell % 8u) * 0.22f;
          float top = 0.8f - (float)(cell / 8u) * 0.4f;
          uint32_t px = (uint32_t)(240.0f + (left + 0.075f) * 240.0f);
          uint32_t py = (uint32_t)(136.0f - (top - 0.075f) * 136.0f);
          uint32_t pixel = ((volatile uint32_t *)0x44000000u)[py * 512u + px];
          probe_printf("pce cull=%d pce=%d facing=%d winding=%d pixel=%06x %s\n", cull,
                       pce, facing, winding, (unsigned)(pixel & 0xffffffu),
                       (pixel & 0xffffffu) ? "drawn" : "gone");
          cell++;
        }
}

/* Whether the upper 2 MiB of a 4 MiB eDRAM are memory of their own. */
static void probe_edram(void)
{
  int hardware = probeGeEdramGetHwSize();
  int size = sceGeEdramGetSize();
  int set;
  probe_printf("edram hw=%08x size=%08x addr=%p translation=%x\n", (unsigned)hardware,
               (unsigned)size, sceGeEdramGetAddr(),
               (unsigned)sceGeEdramSetAddrTranslation(0x400));
  set = sceGeEdramSetSize(0x400000);
  probe_printf("edram set4mb=%08x size_then=%08x\n", (unsigned)set,
               (unsigned)sceGeEdramGetSize());
  if (set == 0) {
    volatile uint32_t *low = (volatile uint32_t *)0x441ffff0u;
    volatile uint32_t *high = (volatile uint32_t *)0x443ffff0u;
    uint32_t keep = *low;
    uint32_t keep_high = *high;
    *high = 0x5a5a1234u;
    *low = 0xa5a5c0deu;
    probe_printf("edram upper=%08x lower=%08x (upper keeps 5a5a1234 if separate)\n",
                 (unsigned)*high, (unsigned)*low);
    *high = keep_high;
    *low = keep;
    probe_printf("edram back=%08x\n", (unsigned)sceGeEdramSetSize(0x200000));
  }
}

int main(void)
{
  g_log = sceIoOpen("ms0:/vmprobe.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
  probe_printf("VitaMips GE probe\n");
  sceGuInit();
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512, PSP_DISPLAY_PIXEL_FORMAT_8888,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  sceGuDisplay(GU_TRUE);
  probe_depth_layout();
  probe_pce();
  sceGuTerm();
  sample68();
  probe_edram();
  probe_printf("probe done\n");
  sceIoClose(g_log);
  sceKernelDelayThread(2000000);
  sceKernelExitGame();
  return 0;
}
