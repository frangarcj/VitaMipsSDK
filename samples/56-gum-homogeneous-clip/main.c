#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGumHomogeneousClip", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define V(color, x, y, z) {color, x, y, z}

static const VitaMipsGeVertexBasic2D identity_points[]
    __attribute__((aligned(16))) = {
  V(0xffffffffu, -0.75f, -0.70f,  0.0f),
  V(0xffff0000u, -0.60f, -0.70f, -2.0f)
};

static const VitaMipsGeVertexBasic2D near_line[]
    __attribute__((aligned(16))) = {
  V(0xff00ffffu, -0.80f, -0.20f, -2.0f),
  V(0xff00ffffu, -0.20f, -0.20f,  0.0f)
};

static const VitaMipsGeVertexBasic2D near_sprite[]
    __attribute__((aligned(16))) = {
  V(0xffff00ffu, 0.10f, -0.70f, -2.0f),
  V(0xffff00ffu, 0.80f,  0.10f,  0.0f)
};

/* One valid sprite and one pair behind the eye in the same PRIM. The old
   all-or-nothing projector rejected the valid pair together with the bad W. */
static const VitaMipsGeVertexBasic2D mixed_w_sprites[]
    __attribute__((aligned(16))) = {
  V(0xff00ff00u, -0.50f, -0.50f, -3.0f),
  V(0xff00ff00u,  0.50f,  0.50f, -3.0f),
  V(0xff0000ffu,  0.70f, -0.60f,  2.0f),
  V(0xff0000ffu,  1.10f, -0.20f,  2.0f)
};

#undef V

static void draw(int primitive, int count,
                 const VitaMipsGeVertexBasic2D *vertices)
{
  sceGumDrawArray(primitive,
                  GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                  count, NULL, vertices);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  int finish_bytes;
  int sync_result;

  printf("VitaMips GUM homogeneous clipping test\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);
  sceGuDepthBuffer((void *)0x44000, 512);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuEnable(GU_CULL_FACE);
  sceGuFrontFace(GU_CCW);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuDepthRange(65535, 0);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClearDepth(0);
  sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

  sceGumMatrixMode(GU_VIEW);
  sceGumLoadIdentity();
  sceGumMatrixMode(GU_MODEL);
  sceGumLoadIdentity();
  sceGumMatrixMode(GU_PROJECTION);
  sceGumLoadIdentity();
  draw(GU_POINTS, 2, identity_points);
  draw(GU_LINES, 2, near_line);
  draw(GU_SPRITES, 2, near_sprite);

  sceGumLoadIdentity();
  sceGumPerspective(60.0f, 480.0f / 272.0f, 1.0f, 10.0f);
  draw(GU_SPRITES, 4, mixed_w_sprites);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GUM homogeneous clipping bytes=%d sync=%d %s\n",
         finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
