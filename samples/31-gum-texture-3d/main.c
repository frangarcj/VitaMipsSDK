#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumTexture3D", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define RED    0xff0000ffu
#define GREEN  0xff00ff00u
#define BLUE   0xffff0000u
#define YELLOW 0xff00ffffu

typedef struct TextureVertex3D {
  float u;
  float v;
  uint32_t color;
  float x;
  float y;
  float z;
} TextureVertex3D;

_Static_assert(sizeof(TextureVertex3D) == 24,
               "PSP textured 3D vertex stride");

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

static const TextureVertex3D quad[4] __attribute__((aligned(16))) = {
  {0.0f, 0.0f, 0xffffffffu, -0.72f, -0.90f, 0.0f},
  {1.0f, 0.0f, 0xffffffffu,  0.72f, -0.90f, 0.0f},
  {0.0f, 1.0f, 0xffffffffu, -0.72f,  0.90f, 0.0f},
  {1.0f, 1.0f, 0xffffffffu,  0.72f,  0.90f, 0.0f}
};

/* For a GU_UV source (u,v,0,1), preserve U/V and make projective Q one. */
static const ScePspFMatrix4 uv_add_q __attribute__((aligned(16))) = {
  {1.0f, 0.0f, 0.0f, 0.0f},
  {0.0f, 1.0f, 0.0f, 0.0f},
  {0.0f, 0.0f, 1.0f, 1.0f},
  {0.0f, 0.0f, 1.0f, 1.0f}
};

static void set_model(float x, float yaw)
{
  const ScePspFVector3 translation = {x, 0.0f, -4.0f};
  const ScePspFVector3 rotation = {0.12f, yaw, 0.0f};
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();
  sceGumTranslate(&translation);
  sceGumRotateXYZ(&rotation);
}

int main(void)
{
  const int vertex_type = GU_TEXTURE_32BITF | GU_COLOR_8888 |
                          GU_VERTEX_32BITF | GU_TRANSFORM_3D;
  const ScePspFVector3 view_translation = {0.0f, 0.0f, 0.0f};
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GUM 3D texture coordinates + UV matrix\n");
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
  sceGumPerspective(55.0f, 480.0f / 272.0f, 0.5f, 10.0f);
  sceGumMatrixMode(GU_VIEW);
  sceGumLoadIdentity();
  sceGumTranslate(&view_translation);

  sceGuTexMode(GU_PSM_8888, 0, 0, 0);
  sceGuTexImage(0, 8, 8, 8, texture);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuTexScale(1.0f, 1.0f);
  sceGuTexOffset(0.0f, 0.0f);
  sceGuEnable(GU_TEXTURE_2D);

  sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0);
  set_model(-0.92f, 0.48f);
  sceGumDrawArray(GU_TRIANGLE_STRIP, vertex_type, 4, NULL, quad);

  sceGuTexMapMode(GU_TEXTURE_MATRIX, 0, 0);
  sceGuTexProjMapMode(GU_UV);
  sceGuSetMatrix(GU_TEXTURE, &uv_add_q);
  set_model(0.92f, -0.48f);
  sceGumDrawArray(GU_TRIANGLE_STRIP, vertex_type, 4, NULL, quad);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM 3D texture bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
