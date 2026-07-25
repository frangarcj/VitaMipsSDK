#include <pspdisplay.h>

#include <stdint.h>

#include <vitamips/display.h>
#include <vitamips/display_model.h>
#include <vitamips/mips/display.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/mips/threadman.h>
#include <vitamips/mips/time.h>
#include <vitamips/rpc_contract.h>

#define PSP_ERROR_POINTER  ((int)0x80000103u)
#define PSP_ERROR_ARGUMENT ((int)0x80000107u)

/* kermit_display keeps an active and a pending framebuffer.  The latter is
   committed by the display interrupt at VBlank; VitaMips publishes the same
   activation point for the ARM presenter. */
static VitaMipsDisplayModel g_display = {
  { 0, PSP_DISPLAY_MODE_LCD, VITAMIPS_DISPLAY_WIDTH,
    VITAMIPS_DISPLAY_HEIGHT, 0, PSP_DISPLAY_PIXEL_FORMAT_8888,
    PSP_DISPLAY_SETBUF_NEXTVSYNC, 0 },
  { 0 },
  0
};
static int32_t g_hcount_adjust;

static int read_timing(VitaMipsDisplayTiming *timing)
{
  while (!vitamips_display_read_vblank(vitamips_display_state(), timing))
    __asm__ volatile("nop");
  return 1;
}

static void commit_pending(void)
{
  VitaMipsDisplayTiming timing;
  if (!g_display.pending_valid)
    return;
  read_timing(&timing);
  vitamips_display_model_commit(&g_display, timing.count);
}

static uint32_t current_hcount(const VitaMipsDisplayTiming *timing)
{
  uint64_t now = vitamips_time_monotonic_us();
  uint64_t elapsed = now > timing->timestamp_us ?
                     now - timing->timestamp_us : 0;
  if (elapsed >= VITAMIPS_DISPLAY_FRAME_US)
    return VITAMIPS_DISPLAY_HCOUNT - 1u;
  return (uint32_t)(elapsed * VITAMIPS_DISPLAY_HCOUNT /
                    VITAMIPS_DISPLAY_FRAME_US);
}

static int set_framebuffer(void *topaddr, uint32_t width, uint32_t height,
                           int bufferwidth, int pixelformat, int sync)
{
  VitaMipsDisplayConfig config;
  VitaMipsDisplayTiming timing;
  uint32_t address = (uint32_t)(uintptr_t)topaddr;
  uint32_t bytes_per_pixel;
  uint32_t bytes;
  uint32_t offset;

  if ((width != VITAMIPS_DISPLAY_WIDTH ||
       height != VITAMIPS_DISPLAY_HEIGHT) &&
      (width != VITAMIPS_VITA_WIDTH || height != VITAMIPS_VITA_HEIGHT))
    return PSP_ERROR_ARGUMENT;
  if (sync != PSP_DISPLAY_SETBUF_NEXTHSYNC &&
      sync != PSP_DISPLAY_SETBUF_NEXTVSYNC)
    return PSP_ERROR_ARGUMENT;
  if (pixelformat < PSP_DISPLAY_PIXEL_FORMAT_565 ||
      pixelformat > PSP_DISPLAY_PIXEL_FORMAT_8888)
    return PSP_ERROR_ARGUMENT;

  if (topaddr) {
    if ((address & 0xfu) != 0 || bufferwidth < (int)width ||
        bufferwidth > 2048 || (bufferwidth & 63) != 0)
      return PSP_ERROR_ARGUMENT;
    bytes_per_pixel = pixelformat == PSP_DISPLAY_PIXEL_FORMAT_8888 ? 4u : 2u;
    bytes = (uint32_t)bufferwidth * height * bytes_per_pixel;
    if (!vitamips_mips_cdram_offset(address, bytes, &offset))
      return PSP_ERROR_ARGUMENT;
  } else if (bufferwidth != 0) {
    return PSP_ERROR_ARGUMENT;
  }

  read_timing(&timing);
  config.framebuffer = address;
  config.mode = PSP_DISPLAY_MODE_LCD;
  config.width = width;
  config.height = height;
  config.buffer_width = (uint32_t)bufferwidth;
  config.pixel_format = (uint32_t)pixelformat;
  config.sync = (uint32_t)sync;
  config.activate_vcount = timing.count +
      (sync == PSP_DISPLAY_SETBUF_NEXTVSYNC ? 1u : 0u);

  vitamips_display_model_set(&g_display, &config);
  vitamips_display_publish(vitamips_display_state(), &config);
  return 0;
}

int sceDisplaySetMode(int mode, int width, int height)
{
  if (mode != PSP_DISPLAY_MODE_LCD || width != (int)VITAMIPS_DISPLAY_WIDTH ||
      height != (int)VITAMIPS_DISPLAY_HEIGHT)
    return PSP_ERROR_ARGUMENT;
  /* The PSP-facing contract remains 480x272 even if the native extension is
     currently presenting a 960x544 buffer. */
  return 0;
}

int sceDisplayGetMode(int *mode, int *width, int *height)
{
  if (!mode || !width || !height)
    return PSP_ERROR_POINTER;
  *mode = PSP_DISPLAY_MODE_LCD;
  *width = (int)VITAMIPS_DISPLAY_WIDTH;
  *height = (int)VITAMIPS_DISPLAY_HEIGHT;
  return 0;
}

/* Nonzero while a native vitamipsDisplaySetFrameBuf published the
   extended 960x544 mode. libpspgu republishes classic-geometry configs
   from its internal FINISH callback on every list; while the extended
   mode is active those republications must not shrink the view, so mode
   changes belong exclusively to the native entry point. */
static int g_extended_mode_active;

int sceDisplaySetFrameBuf(void *topaddr, int bufferwidth, int pixelformat,
                          int sync)
{
  /* A stride of 960+ can only come from the Vita-extended mode. */
  if (topaddr && bufferwidth >= (int)VITAMIPS_VITA_STRIDE)
    return set_framebuffer(topaddr, VITAMIPS_VITA_WIDTH,
                           VITAMIPS_VITA_HEIGHT, bufferwidth, pixelformat,
                           sync);
  if (g_extended_mode_active)
    return 0;
  return set_framebuffer(topaddr, VITAMIPS_DISPLAY_WIDTH,
                         VITAMIPS_DISPLAY_HEIGHT, bufferwidth, pixelformat,
                         sync);
}

int vitamipsDisplaySetFrameBuf(void *topaddr, unsigned int width,
                               unsigned int height, int bufferwidth,
                               int pixelformat, int sync)
{
  int result = set_framebuffer(topaddr, width, height, bufferwidth,
                               pixelformat, sync);
  if (result == 0)
    g_extended_mode_active = width == VITAMIPS_VITA_WIDTH;
  return result;
}

int sceDisplayGetFrameBuf(void **topaddr, int *bufferwidth, int *pixelformat,
                          int sync)
{
  const VitaMipsDisplayConfig *config;
  if (!topaddr || !bufferwidth || !pixelformat)
    return PSP_ERROR_POINTER;
  if (sync != PSP_DISPLAY_SETBUF_NEXTHSYNC &&
      sync != PSP_DISPLAY_SETBUF_NEXTVSYNC)
    return PSP_ERROR_ARGUMENT;
  commit_pending();
  config = vitamips_display_model_get(&g_display, (unsigned)sync);
  *topaddr = (void *)(uintptr_t)config->framebuffer;
  *bufferwidth = (int)config->buffer_width;
  *pixelformat = (int)config->pixel_format;
  return 0;
}

unsigned int sceDisplayGetVcount(void)
{
  VitaMipsDisplayTiming timing;
  read_timing(&timing);
  return timing.count;
}

static int wait_vblank_start(unsigned int count)
{
  uint32_t start;
  if (count == 0)
    return PSP_ERROR_ARGUMENT;
  start = sceDisplayGetVcount();
  while ((uint32_t)(sceDisplayGetVcount() - start) < count)
    vitamips_thread_yield();
  commit_pending();
  return 0;
}

int sceDisplayWaitVblankStart(void) { return wait_vblank_start(1); }
int sceDisplayWaitVblankStartCB(void) { return wait_vblank_start(1); }
int sceDisplayWaitVblankStartMulti(int count)
{
  return count > 0 ? wait_vblank_start((unsigned int)count) :
                     PSP_ERROR_ARGUMENT;
}
int sceDisplayWaitVblankStartMultiCB(int count)
{
  return sceDisplayWaitVblankStartMulti(count);
}

int sceDisplayIsVblank(void)
{
  VitaMipsDisplayTiming timing;
  read_timing(&timing);
  return current_hcount(&timing) < VITAMIPS_DISPLAY_VBLANK_LINES;
}

int sceDisplayWaitVblank(void)
{
  return sceDisplayIsVblank() ? 0 : wait_vblank_start(1);
}

int sceDisplayWaitVblankCB(void) { return sceDisplayWaitVblank(); }

int sceDisplayGetCurrentHcount(void)
{
  VitaMipsDisplayTiming timing;
  read_timing(&timing);
  return (int)current_hcount(&timing);
}

int sceDisplayGetAccumulatedHcount(void)
{
  VitaMipsDisplayTiming timing;
  uint32_t accumulated;
  read_timing(&timing);
  accumulated = timing.count * VITAMIPS_DISPLAY_HCOUNT +
                current_hcount(&timing) + (uint32_t)g_hcount_adjust;
  return (int)(accumulated & 0x7fffffffu);
}

int sceDisplayAdjustAccumulatedHcount(int value)
{
  VitaMipsDisplayTiming timing;
  uint32_t base;
  if (value < 0)
    return PSP_ERROR_ARGUMENT;
  read_timing(&timing);
  base = timing.count * VITAMIPS_DISPLAY_HCOUNT + current_hcount(&timing);
  g_hcount_adjust = (int32_t)((uint32_t)value - base);
  return 0;
}

int sceDisplayGetVblankRest(void)
{
  int rest = (int)VITAMIPS_DISPLAY_VBLANK_LINES -
             sceDisplayGetCurrentHcount();
  return rest > 0 ? rest : -1;
}

int sceDisplayIsVsync(void) { return sceDisplayGetCurrentHcount() == 0; }
int sceDisplayIsForeground(void) { return 1; }
float sceDisplayGetFramePerSec(void) { return 59.94005995f; }
