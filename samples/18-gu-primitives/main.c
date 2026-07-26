#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuPrimitives", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define V(c, px, py) {c, px, py, 32768.0f}

static const VitaMipsGeVertexBasic2D points[] __attribute__((aligned(16))) = {
  V(0xffffffffu, 20.0f, 20.0f), V(0xffffffffu, 30.0f, 20.0f),
  V(0xffffffffu, 40.0f, 20.0f), V(0xffffffffu, 50.0f, 20.0f)
};

static const VitaMipsGeVertexBasic2D lines[] __attribute__((aligned(16))) = {
  V(0xff00ffffu, 20.0f, 40.0f), V(0xff00ffffu, 150.0f, 40.0f),
  V(0xff00ffffu, 20.0f, 55.0f), V(0xff00ffffu, 150.0f, 75.0f)
};

static const VitaMipsGeVertexBasic2D line_strip[]
    __attribute__((aligned(16))) = {
  V(0xffff8000u, 180.0f, 75.0f), V(0xffff8000u, 220.0f, 35.0f),
  V(0xffff8000u, 260.0f, 75.0f), V(0xffff8000u, 300.0f, 35.0f)
};

static const VitaMipsGeVertexBasic2D triangle_strip[]
    __attribute__((aligned(16))) = {
  V(0xff00ff00u, 30.0f, 110.0f), V(0xff00ff00u, 30.0f, 230.0f),
  V(0xff00ff00u, 170.0f, 110.0f), V(0xff00ff00u, 170.0f, 230.0f)
};

static const VitaMipsGeVertexBasic2D triangle_fan[]
    __attribute__((aligned(16))) = {
  V(0xffff0000u, 265.0f, 170.0f),
  V(0xffff0000u, 265.0f, 105.0f), V(0xffff0000u, 330.0f, 140.0f),
  V(0xffff0000u, 305.0f, 225.0f), V(0xffff0000u, 225.0f, 225.0f),
  V(0xffff0000u, 200.0f, 140.0f), V(0xffff0000u, 265.0f, 105.0f)
};

static const VitaMipsGeVertexBasic2D sprite[] __attribute__((aligned(16))) = {
  V(0xff00ff00u, 365.0f, 110.0f),
  V(0xffff00ffu, 455.0f, 230.0f)
};

static void draw(int primitive, int count,
                 const VitaMipsGeVertexBasic2D *vertices)
{
  sceGuDrawArray(primitive,
                 GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 count, NULL, vertices);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips PSPSDK GU primitive gallery\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceGuStart(GU_DIRECT, list);
  /* A real PSP program must claim an explicit, legal draw target before
     drawing - relying on whatever the loader left latched is undefined
     behavior on real hardware. */
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDepthBuffer((void *)0x44000, 512);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuDepthRange(65535, 0);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

  draw(GU_POINTS, sizeof(points) / sizeof(points[0]), points);
  draw(GU_LINES, sizeof(lines) / sizeof(lines[0]), lines);
  draw(GU_LINE_STRIP, sizeof(line_strip) / sizeof(line_strip[0]), line_strip);
  draw(GU_TRIANGLE_STRIP,
       sizeof(triangle_strip) / sizeof(triangle_strip[0]), triangle_strip);
  draw(GU_TRIANGLE_FAN,
       sizeof(triangle_fan) / sizeof(triangle_fan[0]), triangle_fan);
  draw(GU_SPRITES, sizeof(sprite) / sizeof(sprite[0]), sprite);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GU primitive gallery bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");

  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
