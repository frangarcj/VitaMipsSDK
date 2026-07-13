#include <pspdisplay.h>

#include <stdint.h>

#include <vitamips/display.h>
#include <vitamips/mips/runtime.h>

#define PSP_ERROR_POINTER  ((int)0x80000103u)
#define PSP_ERROR_ARGUMENT ((int)0x80000107u)

static VitaMipsDisplayConfig g_display = {
  0, PSP_DISPLAY_MODE_LCD, VITAMIPS_DISPLAY_WIDTH,
  VITAMIPS_DISPLAY_HEIGHT, 0, PSP_DISPLAY_PIXEL_FORMAT_8888,
  PSP_DISPLAY_SETBUF_NEXTVSYNC
};

static void publish(void)
{
  vitamips_display_publish(vitamips_display_state(), &g_display);
}

int sceDisplaySetMode(int mode, int width, int height)
{
  if (mode != PSP_DISPLAY_MODE_LCD || width != (int)VITAMIPS_DISPLAY_WIDTH ||
      height != (int)VITAMIPS_DISPLAY_HEIGHT)
    return PSP_ERROR_ARGUMENT;
  g_display.mode = (uint32_t)mode;
  g_display.width = (uint32_t)width;
  g_display.height = (uint32_t)height;
  publish();
  return 0;
}

int sceDisplayGetMode(int *mode, int *width, int *height)
{
  if (!mode || !width || !height)
    return PSP_ERROR_POINTER;
  *mode = (int)g_display.mode;
  *width = (int)g_display.width;
  *height = (int)g_display.height;
  return 0;
}

int sceDisplaySetFrameBuf(void *topaddr, int bufferwidth, int pixelformat,
                          int sync)
{
  uintptr_t address = (uintptr_t)topaddr;
  if (topaddr && ((address & 0xfu) != 0 || bufferwidth < 480 ||
                  bufferwidth > 2048))
    return PSP_ERROR_ARGUMENT;
  if (pixelformat < PSP_DISPLAY_PIXEL_FORMAT_565 ||
      pixelformat > PSP_DISPLAY_PIXEL_FORMAT_8888 ||
      (sync != PSP_DISPLAY_SETBUF_NEXTHSYNC &&
       sync != PSP_DISPLAY_SETBUF_NEXTVSYNC))
    return PSP_ERROR_ARGUMENT;
  g_display.framebuffer = (uint32_t)address;
  g_display.buffer_width = (uint32_t)bufferwidth;
  g_display.pixel_format = (uint32_t)pixelformat;
  g_display.sync = (uint32_t)sync;
  publish();
  return 0;
}

int sceDisplayGetFrameBuf(void **topaddr, int *bufferwidth, int *pixelformat,
                          int sync)
{
  if (!topaddr || !bufferwidth || !pixelformat)
    return PSP_ERROR_POINTER;
  if (sync != PSP_DISPLAY_SETBUF_NEXTHSYNC &&
      sync != PSP_DISPLAY_SETBUF_NEXTVSYNC)
    return PSP_ERROR_ARGUMENT;
  *topaddr = (void *)(uintptr_t)g_display.framebuffer;
  *bufferwidth = (int)g_display.buffer_width;
  *pixelformat = (int)g_display.pixel_format;
  return 0;
}

unsigned int sceDisplayGetVcount(void)
{
  uint32_t count;
  /* ARM owns this field. Zero is the unpublished startup sentinel; waiting
     here prevents a fake 0 -> current-vcount jump in the first PSP sample. */
  while ((count = vitamips_display_state()->vblank_count) == 0)
    __asm__ volatile("nop");
  return count;
}

int sceDisplayWaitVblankStart(void)
{
  uint32_t start = sceDisplayGetVcount();
  while (sceDisplayGetVcount() == start)
    __asm__ volatile("nop");
  return 0;
}

int sceDisplayWaitVblankStartCB(void) { return sceDisplayWaitVblankStart(); }
int sceDisplayWaitVblank(void) { return sceDisplayWaitVblankStart(); }
int sceDisplayWaitVblankCB(void) { return sceDisplayWaitVblankStart(); }
int sceDisplayIsForeground(void) { return 1; }
int sceDisplayIsVblank(void) { return 0; }
float sceDisplayGetFramePerSec(void) { return 59.94005995f; }
