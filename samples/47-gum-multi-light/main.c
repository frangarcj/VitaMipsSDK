#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumMultiLight", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

typedef struct LightVertex {
  float nx;
  float ny;
  float nz;
  float x;
  float y;
  float z;
} LightVertex;

_Static_assert(sizeof(LightVertex) == 24, "PSP multi-light vertex stride");

#define PANEL(normal_x, normal_z) \
  {normal_x, 0.0f, normal_z, -0.42f, -0.75f, 0.0f}, \
  {normal_x, 0.0f, normal_z,  0.42f, -0.75f, 0.0f}, \
  {normal_x, 0.0f, normal_z, -0.42f,  0.75f, 0.0f}, \
  {normal_x, 0.0f, normal_z,  0.42f,  0.75f, 0.0f}

static const LightVertex normal_z[4] __attribute__((aligned(16))) = {
  PANEL(0.0f, 1.0f)
};
static const LightVertex normal_x[4] __attribute__((aligned(16))) = {
  PANEL(1.0f, 0.0f)
};
static const LightVertex normal_xz[4] __attribute__((aligned(16))) = {
  PANEL(0.70710678f, 0.70710678f)
};
static const LightVertex normal_back[4] __attribute__((aligned(16))) = {
  PANEL(-0.70710678f, -0.70710678f)
};

#undef PANEL

static void draw_panel(float x, const LightVertex *vertices)
{
  const ScePspFVector3 translation = {x, 0.0f, -4.0f};
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();
  sceGumTranslate(&translation);
  sceGumDrawArray(GU_TRIANGLE_STRIP,
                  GU_NORMAL_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                  4, NULL, vertices);
}

int main(void)
{
  const ScePspFVector3 direction_z = {0.0f, 0.0f, 1.0f};
  const ScePspFVector3 direction_x = {1.0f, 0.0f, 0.0f};
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GUM additive directional lights test\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDepthBuffer((void *)0x44000, 512);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_FOG);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

  sceGumMatrixMode(GU_PROJECTION);
  sceGumLoadIdentity();
  sceGumPerspective(60.0f, 480.0f / 272.0f, 0.5f, 12.0f);
  sceGumMatrixMode(GU_VIEW);
  sceGumLoadIdentity();

  sceGuModelColor(0x00000000u, 0xffffffffu, 0xffffffffu, 0x00000000u);
  sceGuColorMaterial(0);
  sceGuAmbient(0xff101010u);
  sceGuLight(0, GU_DIRECTIONAL, GU_DIFFUSE, &direction_z);
  sceGuLightColor(0, GU_DIFFUSE, 0x000000a0u);
  sceGuLight(1, GU_DIRECTIONAL, GU_DIFFUSE, &direction_x);
  sceGuLightColor(1, GU_DIFFUSE, 0x0000a000u);
  sceGuEnable(GU_LIGHTING);
  sceGuEnable(GU_LIGHT0);
  sceGuEnable(GU_LIGHT1);

  draw_panel(-2.25f, normal_z);
  draw_panel(-0.75f, normal_x);
  draw_panel(0.75f, normal_xz);
  draw_panel(2.25f, normal_back);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM multi light bytes=%d sync=%d %s\n", finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
