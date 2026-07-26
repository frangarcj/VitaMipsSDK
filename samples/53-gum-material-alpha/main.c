#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumMaterialAlpha", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

typedef struct MaterialAlphaVertex {
  uint32_t color;
  float nx;
  float ny;
  float nz;
  float x;
  float y;
  float z;
} MaterialAlphaVertex;

_Static_assert(sizeof(MaterialAlphaVertex) == 28,
               "PSP material-alpha vertex stride");

#define VERTEX(px, py) \
  {0x40ffffffu, 0.0f, 0.0f, 1.0f, px, py, 0.0f}
static const MaterialAlphaVertex panel[4] __attribute__((aligned(16))) = {
  VERTEX(-0.7f, -0.9f), VERTEX(0.7f, -0.9f),
  VERTEX(-0.7f,  0.9f), VERTEX(0.7f,  0.9f)
};
#undef VERTEX

static void draw_panel(float x)
{
  const ScePspFVector3 translation = {x, 0.0f, -4.0f};
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();
  sceGumTranslate(&translation);
  sceGumDrawArray(GU_TRIANGLE_STRIP,
                  GU_COLOR_8888 | GU_NORMAL_32BITF |
                  GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                  4, NULL, panel);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GUM material alpha test\n");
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
  sceGuClearColor(0xffff0000u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

  sceGumMatrixMode(GU_PROJECTION);
  sceGumLoadIdentity();
  sceGumPerspective(60.0f, 480.0f / 272.0f, 0.5f, 12.0f);
  sceGumMatrixMode(GU_VIEW);
  sceGumLoadIdentity();

  sceGuModelColor(0x000000ffu, 0x00000000u,
                  0x00000000u, 0x00000000u);
  sceGuMaterial(GU_AMBIENT, 0x80000000u);
  sceGuAmbient(0x80000000u);
  sceGuEnable(GU_LIGHTING);
  sceGuEnable(GU_BLEND);
  sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

  sceGuColorMaterial(0);
  draw_panel(-1.0f); /* alpha = global 1/2 * fixed material 1/2 */
  sceGuColorMaterial(GU_AMBIENT);
  draw_panel(1.0f);  /* alpha = global 1/2 * vertex 1/4 */

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM material alpha bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
