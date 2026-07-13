#include <pspdisplay.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/display.h>
#include <vitamips/mips/display.h>

PSP_MODULE_INFO("VitaMipsNativeDisplay", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

int main(void)
{
  volatile uint32_t *framebuffer =
      (volatile uint32_t *)(uintptr_t)VITAMIPS_DEBUG_FB_ADDR;
  unsigned int x;
  unsigned int y;
  unsigned int pulse;
  int result;

  printf("VitaMips native 960x544 display sample\n");
  for (y = 0; y < VITAMIPS_VITA_HEIGHT; y++) {
    for (x = 0; x < VITAMIPS_VITA_WIDTH; x++) {
      uint32_t red = x * 255u / (VITAMIPS_VITA_WIDTH - 1u);
      uint32_t green = y * 255u / (VITAMIPS_VITA_HEIGHT - 1u);
      uint32_t blue = ((x >> 5) ^ (y >> 5)) & 1u ? 0xd0u : 0x20u;
      framebuffer[y * VITAMIPS_VITA_STRIDE + x] =
          red | (green << 8) | (blue << 16) | 0xff000000u;
    }
  }
  result = vitamipsDisplaySetFrameBuf((void *)framebuffer,
                                      VITAMIPS_VITA_WIDTH,
                                      VITAMIPS_VITA_HEIGHT,
                                      VITAMIPS_VITA_STRIDE,
                                      PSP_DISPLAY_PIXEL_FORMAT_8888,
                                      PSP_DISPLAY_SETBUF_NEXTVSYNC);
  for (pulse = 0; pulse < 3; pulse++)
    sceDisplayWaitVblankStart();
  printf("native display result=%d vcount=%u %s\n", result,
         sceDisplayGetVcount(), result == 0 ? "PASS" : "FAIL");
  sceKernelExitGame();
  return 0;
}
