#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuTriangle", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

static void draw_triangle(uint32_t color, float z,
                          float x0, float y0,
                          float x1, float y1,
                          float x2, float y2)
{
  VitaMipsGeVertexBasic2D *vertices =
      sceGuGetMemory(3u * sizeof(*vertices));

  vertices[0] = (VitaMipsGeVertexBasic2D){color, x0, y0, z};
  vertices[1] = (VitaMipsGeVertexBasic2D){color, x1, y1, z};
  vertices[2] = (VitaMipsGeVertexBasic2D){color, x2, y2, z};
  sceGuDrawArray(GU_TRIANGLES,
                 GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 3, 0, vertices);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;
  int init_result;
  unsigned int direct_lists;
  unsigned int published_lists;
  int pass;

  printf("VitaMips PSPSDK GU triangle\n");
  init_result = sceGuInit();
  if (init_result < 0) {
    printf("sceGuInit failed: %d\n", init_result);
    sceKernelExitGame();
    return 1;
  }
  printf("sceGuInit=%d\n", init_result);

  printf("sceGuStart=%d\n", sceGuStart(GU_DIRECT, list));
  /* A real PSP program must claim an explicit, legal draw target before
     drawing - relying on whatever the loader left latched is undefined
     behavior on real hardware. */
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDepthBuffer((void *)0x44000, 512);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuDepthRange(65535, 0);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearStencil(0);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT |
             GU_DEPTH_BUFFER_BIT);

  /* Cull regression: GU_CCW keeps the left winding and rejects its mirror. */
  sceGuEnable(GU_CULL_FACE);
  sceGuFrontFace(GU_CCW);
  sceGuDisable(GU_DEPTH_TEST);
  draw_triangle(0xffffff00u, 32768.0f,
                120.0f, 32.0f, 48.0f, 120.0f, 192.0f, 120.0f);
  draw_triangle(0xff00ffffu, 32768.0f,
                360.0f, 32.0f, 432.0f, 120.0f, 288.0f, 120.0f);

  /* Depth regression: the later green triangle is behind the red one. */
  sceGuDisable(GU_CULL_FACE);
  sceGuEnable(GU_DEPTH_TEST);
  sceGuDepthFunc(GU_GEQUAL);
  sceGuDepthMask(0);
  draw_triangle(0xff0000ffu, 49152.0f,
                240.0f, 144.0f, 96.0f, 248.0f, 384.0f, 248.0f);
  draw_triangle(0xff00ff00u, 16384.0f,
                240.0f, 144.0f, 96.0f, 248.0f, 384.0f, 248.0f);
  printf("GE cull/depth pattern emitted\n");
  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  direct_lists = (unsigned int)vitamips_ge_direct_list_count();
  published_lists = (unsigned int)vitamips_ge_published_list_count();
  pass = sync_result == PSP_GE_LIST_DONE && direct_lists >= 1u;
  printf("GU list bytes=%d sync=%d direct=%u copy=%u %s\n",
         finish_bytes, sync_result, direct_lists, published_lists,
         pass ? "PASS" : "FAIL");

  /* Log-based frame oracle: read rendered pixels straight from eDRAM (the
     framebuffer memory is the source of truth) through the uncached mirror,
     well after the GPU has retired the list. Expected 565 values: cyan
     triangle 0xffe0, depth-test red winner 0x001f, background 0x1881. A
     verifier that greps these survives display/capture-path changes. */
  {
    volatile uint16_t *fb = (volatile uint16_t *)(0xA0000000u |
        (uint32_t)(uintptr_t)sceGeEdramGetAddr());
    uint16_t cyan;
    uint16_t depth_pixel;
    uint16_t background;
    int probe_wait;
    for (probe_wait = 0; probe_wait < 30; probe_wait++)
      sceDisplayWaitVblankStart();
    cyan = fb[80 * 512 + 120];
    depth_pixel = fb[200 * 512 + 240];
    background = fb[20 * 512 + 450];
    printf("probe cyan(120,80)=%04x depth(240,200)=%04x bg(450,20)=%04x\n",
           cyan, depth_pixel, background);
    printf("GU cull depth %s\n",
           cyan == 0xffe0u && depth_pixel == 0x001fu &&
                   background == 0x1881u ?
               "PASS" : "FAIL");
  }

  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
