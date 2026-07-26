#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumScreenPrimitives", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define V(c, px, py, pz) {c, px, py, pz}

static const VitaMipsGeVertexBasic2D points[] __attribute__((aligned(16))) = {
  V(0xffffffffu, -0.90f, -0.65f, 0.0f),
  V(0xffffffffu, -0.75f, -0.65f, 0.0f),
  V(0xffffffffu, -0.60f, -0.65f, 0.0f)
};

static const VitaMipsGeVertexBasic2D line[] __attribute__((aligned(16))) = {
  V(0xff00ffffu, -1.10f, 0.65f, 0.0f),
  V(0xff00ffffu, -0.10f, 0.65f, 0.0f)
};

static const VitaMipsGeVertexBasic2D line_strip[]
    __attribute__((aligned(16))) = {
  V(0xffff8000u, -0.10f, 0.20f, 0.0f),
  V(0xffff8000u,  0.20f, 0.70f, 0.0f),
  V(0xffff8000u,  0.50f, 0.20f, 0.0f),
  V(0xffff8000u,  0.80f, 0.70f, 0.0f)
};

static const VitaMipsGeVertexBasic2D sprite[] __attribute__((aligned(16))) = {
  V(0xff00ff00u, 0.20f, -0.75f, 0.0f),
  V(0xffff00ffu, 1.05f,  0.15f, 0.8f)
};

static void draw(int primitive, int count,
                 const VitaMipsGeVertexBasic2D *vertices)
{
  sceGumDrawArray(primitive,
                  GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                  count, NULL, vertices);
}

int main(void)
{
  const ScePspFVector3 view_translation = {0.0f, 0.0f, -3.0f};
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GUM projected primitive gallery\n");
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
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuDepthRange(65535, 0);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
  /* GE culling does not apply to points, lines or rectangles. */
  sceGuEnable(GU_CULL_FACE);
  sceGuFrontFace(GU_CCW);
  sceGuDisable(GU_DEPTH_TEST);

  sceGumMatrixMode(GU_PROJECTION);
  sceGumLoadIdentity();
  sceGumPerspective(60.0f, 480.0f / 272.0f, 0.5f, 10.0f);
  sceGumMatrixMode(GU_VIEW);
  sceGumLoadIdentity();
  sceGumTranslate(&view_translation);
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();

  draw(GU_POINTS, sizeof(points) / sizeof(points[0]), points);
  draw(GU_LINES, sizeof(line) / sizeof(line[0]), line);
  draw(GU_LINE_STRIP, sizeof(line_strip) / sizeof(line_strip[0]), line_strip);
  draw(GU_SPRITES, sizeof(sprite) / sizeof(sprite[0]), sprite);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM projected primitives bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
