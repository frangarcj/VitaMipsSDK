#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuListUserRam", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* A normal PSP program keeps its display lists in user RAM at KU0 addresses,
   and libpspgu writes them through the KU1 alias. Run that for real: the main
   list in the lower ARM block, a called list in the upper one, and enough
   commands that the called list outgrows the resolver's first window. */
#define LIST_ADDRESS ((void *)(uintptr_t)0x08900000u)
#define CALLED_ADDRESS ((void *)(uintptr_t)0x0b100000u)
#define STRIDE 512u
#define CALLED_PADDING 1500

static uint16_t read_pixel(uint32_t x, uint32_t y)
{
  return *(volatile uint16_t *)(0xa0000000u |
      ((uint32_t)(uintptr_t)sceGeEdramGetAddr() + 2u * (y * STRIDE + x)));
}

static void sprite(float x, uint32_t color)
{
  VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
  v[0] = (VitaMipsGeVertexBasic2D){color, x, 40.0f, 0.0f};
  v[1] = (VitaMipsGeVertexBasic2D){color, x + 32.0f, 72.0f, 0.0f};
  sceGuDrawArray(GU_SPRITES,
                 GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 2, NULL, v);
}

int main(void)
{
  uint16_t main_pixel;
  uint16_t early_pixel;
  uint16_t late_pixel;
  uint32_t passed = 0;
  int padding;
  int sync;

  printf("VitaMips GU list in user RAM\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);

  sceGuStart(GU_CALL, CALLED_ADDRESS);
  sprite(120.0f, 0xff00ff00u);
  for (padding = 0; padding < CALLED_PADDING; padding++)
    sceGuAmbient(0xffffffffu);
  sprite(200.0f, 0xffff0000u);
  sceGuFinish();

  sceGuStart(GU_DIRECT, LIST_ADDRESS);
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, STRIDE);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  sprite(40.0f, 0xff0000ffu);
  sceGuCallList(CALLED_ADDRESS);
  sceGuFinish();
  sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

  /* 5650 keeps red in the low bits. */
  main_pixel = read_pixel(56u, 56u);
  early_pixel = read_pixel(136u, 56u);
  late_pixel = read_pixel(216u, 56u);
  passed += main_pixel == 0x001fu;
  passed += early_pixel == 0x07e0u;
  passed += late_pixel == 0xf800u;
  printf("list-user-ram main=%04x called-start=%04x called-end=%04x\n",
         main_pixel, early_pixel, late_pixel);
  printf("list-user-ram cases=3 passed=%u sync=%d %s\n", (unsigned)passed, sync,
         passed == 3u && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
