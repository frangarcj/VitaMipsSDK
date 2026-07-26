#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumSpecular", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

typedef struct SpecularVertex {
  float u;
  float v;
  float nx;
  float ny;
  float nz;
  float x;
  float y;
  float z;
} SpecularVertex;

_Static_assert(sizeof(SpecularVertex) == 32, "PSP specular vertex stride");

static const uint32_t gray_texture[8 * 8] __attribute__((aligned(16))) = {
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u,
  0xff202020u, 0xff202020u, 0xff202020u, 0xff202020u
};

#define PANEL(nx_value, nz_value) \
  {0.0f, 0.0f, nx_value, 0.0f, nz_value, -0.55f, -0.9f, 0.0f}, \
  {1.0f, 0.0f, nx_value, 0.0f, nz_value,  0.55f, -0.9f, 0.0f}, \
  {0.0f, 1.0f, nx_value, 0.0f, nz_value, -0.55f,  0.9f, 0.0f}, \
  {1.0f, 1.0f, nx_value, 0.0f, nz_value,  0.55f,  0.9f, 0.0f}

static const SpecularVertex full_panel[4] __attribute__((aligned(16))) = {
  PANEL(0.0f, 1.0f)
};

static const SpecularVertex half_panel[4] __attribute__((aligned(16))) = {
  PANEL(0.70710678f, 0.70710678f)
};

#undef PANEL

static void draw_panel(float x, const SpecularVertex *vertices)
{
  const ScePspFVector3 translation = {x, 0.0f, -5.0f};
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();
  sceGumTranslate(&translation);
  sceGumDrawArray(GU_TRIANGLE_STRIP,
                  GU_TEXTURE_32BITF | GU_NORMAL_32BITF |
                  GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                  4, NULL, vertices);
}

int main(void)
{
  const ScePspFVector3 light_direction = {0.0f, 0.0f, 1.0f};
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GUM specular test\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDepthBuffer((void *)0x44000, 512);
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

  sceGuModelColor(0x00000000u, 0x00000000u,
                  0x00000000u, 0x00ffffffu);
  sceGuColorMaterial(0);
  sceGuAmbient(0xff000000u);
  sceGuSpecular(2.0f);
  sceGuLight(0, GU_DIRECTIONAL, GU_DIFFUSE_AND_SPECULAR, &light_direction);
  sceGuLightColor(0, GU_DIFFUSE, 0x00000000u);
  sceGuLightColor(0, GU_SPECULAR, 0x000000ffu);
  sceGuEnable(GU_LIGHTING);
  sceGuEnable(GU_LIGHT0);

  sceGuDisable(GU_TEXTURE_2D);
  sceGuLightMode(GU_SINGLE_COLOR);
  draw_panel(-2.4f, half_panel); /* untextured pow(sqrt(1/2), 2) = 1/2 */

  sceGuTexMode(GU_PSM_8888, 0, 0, 0);
  sceGuTexImage(0, 8, 8, 8, gray_texture);
  sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuTexScale(1.0f, 1.0f);
  sceGuTexOffset(0.0f, 0.0f);
  sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0);
  sceGuEnable(GU_TEXTURE_2D);

  sceGuLightMode(GU_SINGLE_COLOR);
  draw_panel(-0.8f, full_panel); /* specular is modulated by the gray texel */
  sceGuLightMode(GU_SEPARATE_SPECULAR_COLOR);
  draw_panel(0.8f, full_panel);  /* full red specular is added after texture */
  draw_panel(2.4f, half_panel);  /* separate red specular at factor 1/2 */

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM specular bytes=%d sync=%d %s\n", finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
