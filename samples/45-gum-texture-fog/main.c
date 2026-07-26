#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumTextureFog", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define RED    0xff0000ffu
#define GREEN  0xff00ff00u
#define BLUE   0xffff0000u
#define YELLOW 0xff00ffffu

typedef struct FogTextureVertex {
  float u;
  float v;
  uint32_t color;
  float x;
  float y;
  float z;
} FogTextureVertex;

_Static_assert(sizeof(FogTextureVertex) == 24,
               "PSP textured fog vertex stride");

static const uint32_t texture[8 * 8] __attribute__((aligned(16))) = {
  RED, RED, RED, RED, GREEN, GREEN, GREEN, GREEN,
  RED, RED, RED, RED, GREEN, GREEN, GREEN, GREEN,
  RED, RED, RED, RED, GREEN, GREEN, GREEN, GREEN,
  RED, RED, RED, RED, GREEN, GREEN, GREEN, GREEN,
  BLUE, BLUE, BLUE, BLUE, YELLOW, YELLOW, YELLOW, YELLOW,
  BLUE, BLUE, BLUE, BLUE, YELLOW, YELLOW, YELLOW, YELLOW,
  BLUE, BLUE, BLUE, BLUE, YELLOW, YELLOW, YELLOW, YELLOW,
  BLUE, BLUE, BLUE, BLUE, YELLOW, YELLOW, YELLOW, YELLOW
};

static const FogTextureVertex panel[4] __attribute__((aligned(16))) = {
  {0.0f, 0.0f, 0xffffffffu, -0.65f, -0.90f, 0.0f},
  {1.0f, 0.0f, 0xffffffffu,  0.65f, -0.90f, 0.0f},
  {0.0f, 1.0f, 0xffffffffu, -0.65f,  0.90f, 0.0f},
  {1.0f, 1.0f, 0xffffffffu,  0.65f,  0.90f, 0.0f}
};

static void draw_panel(float x, float distance)
{
  const ScePspFVector3 translation = {x, 0.0f, -distance};
  const ScePspFVector3 scale = {distance / 6.0f, distance / 6.0f, 1.0f};
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();
  sceGumTranslate(&translation);
  sceGumScale(&scale);
  sceGumDrawArray(GU_TRIANGLE_STRIP,
                  GU_TEXTURE_32BITF | GU_COLOR_8888 |
                  GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                  4, NULL, panel);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GUM textured linear fog test\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDepthBuffer((void *)0x44000, 512);
  sceGuDisable(GU_LIGHTING);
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

  sceGuTexMode(GU_PSM_8888, 0, 0, 0);
  sceGuTexImage(0, 8, 8, 8, texture);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuTexScale(1.0f, 1.0f);
  sceGuTexOffset(0.0f, 0.0f);
  sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0);
  sceGuEnable(GU_TEXTURE_2D);

  sceGuFog(3.0f, 9.0f, BLUE);
  sceGuEnable(GU_FOG);
  draw_panel(-1.55f, 3.0f);
  draw_panel(0.0f, 6.0f);
  draw_panel(4.65f, 9.0f);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM texture fog bytes=%d sync=%d %s\n", finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
