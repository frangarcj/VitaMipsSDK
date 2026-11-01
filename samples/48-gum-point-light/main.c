#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumPointLight", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

typedef struct LightVertex {
  float nx;
  float ny;
  float nz;
  float x;
  float y;
  float z;
} LightVertex;

_Static_assert(sizeof(LightVertex) == 24, "PSP point-light vertex stride");

/* Every vertex of a panel lies on one sphere around the light at the origin,
   and its normal points exactly at the light. Therefore dot(N,L)=1 and each
   panel isolates one attenuation equation without a perspective gradient. */
static const LightVertex constant_panel[4] __attribute__((aligned(16))) = {
  { 0.62857143f,  0.17142857f, 0.75862389f, -2.2f, -0.6f, -2.65518361f},
  { 0.51428571f,  0.17142857f, 0.84031092f, -1.8f, -0.6f, -2.94108823f},
  { 0.62857143f, -0.17142857f, 0.75862389f, -2.2f,  0.6f, -2.65518361f},
  { 0.51428571f, -0.17142857f, 0.84031092f, -1.8f,  0.6f, -2.94108823f}
};

static const LightVertex linear_panel[4] __attribute__((aligned(16))) = {
  { 0.08750000f,  0.16250000f, 0.98282120f, -0.35f, -0.65f, -3.93128480f},
  {-0.08750000f,  0.16250000f, 0.98282120f,  0.35f, -0.65f, -3.93128480f},
  { 0.08750000f, -0.16250000f, 0.98282120f, -0.35f,  0.65f, -3.93128480f},
  {-0.08750000f, -0.16250000f, 0.98282120f,  0.35f,  0.65f, -3.93128480f}
};

static const LightVertex quadratic_panel[4] __attribute__((aligned(16))) = {
  {-0.40000000f,  0.13333333f, 0.90676470f, 1.8f, -0.6f, -4.08044115f},
  {-0.48888889f,  0.13333333f, 0.86209621f, 2.2f, -0.6f, -3.87943295f},
  {-0.40000000f, -0.13333333f, 0.90676470f, 1.8f,  0.6f, -4.08044115f},
  {-0.48888889f, -0.13333333f, 0.86209621f, 2.2f,  0.6f, -3.87943295f}
};

static void draw_panel(const LightVertex *vertices)
{
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();
  sceGumDrawArray(GU_TRIANGLE_STRIP,
                  GU_NORMAL_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                  4, NULL, vertices);
}

int main(void)
{
  const ScePspFVector3 light_position = {0.0f, 0.0f, 0.0f};
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GUM point-light attenuation test\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }

  sceGuStart(GU_DIRECT, list);

  sceGuShadeModel(GU_SMOOTH);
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
  sceGuLight(0, GU_POINTLIGHT, GU_DIFFUSE, &light_position);
  sceGuLightColor(0, GU_DIFFUSE, 0x000000c0u);
  sceGuEnable(GU_LIGHTING);
  sceGuEnable(GU_LIGHT0);

  sceGuLightAtt(0, 4.0f / 3.0f, 0.0f, 0.0f);
  draw_panel(constant_panel);       /* attenuation = 3/4 */
  sceGuLightAtt(0, 0.0f, 0.5f, 0.0f);
  draw_panel(linear_panel);         /* attenuation = 1/(.5*4) = 1/2 */
  sceGuLightAtt(0, 0.0f, 0.0f, 16.0f / 81.0f);
  draw_panel(quadratic_panel);      /* attenuation = 1/(16/81*4.5^2) = 1/4 */

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM point light bytes=%d sync=%d %s\n", finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
