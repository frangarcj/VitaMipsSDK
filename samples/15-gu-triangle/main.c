#include <pspdisplay.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuTriangle", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  VitaMipsGeVertexBasic2D *vertices;
  int finish_bytes;
  int sync_result;
  int init_result;

  printf("VitaMips PSPSDK GU triangle\n");
  init_result = sceGuInit();
  if (init_result < 0) {
    printf("sceGuInit failed: %d\n", init_result);
    sceKernelExitGame();
    return 1;
  }
  printf("sceGuInit=%d\n", init_result);

  printf("sceGuStart=%d\n", sceGuStart(GU_DIRECT, list));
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

  sceGuScissor(32, 24, 384, 224);
  sceGuEnable(GU_CULL_FACE);
  sceGuFrontFace(GU_CCW);
  sceGuEnable(GU_DEPTH_TEST);
  sceGuDepthFunc(GU_GEQUAL);
  sceGuDepthMask(0);

  vertices = sceGuGetMemory(3u * sizeof(*vertices));
  vertices[0].color = 0xff0000ffu;
  vertices[0].x = 240.0f;
  vertices[0].y = 32.0f;
  vertices[0].z = 32768.0f;
  vertices[1].color = 0xff00ff00u;
  vertices[1].x = 48.0f;
  vertices[1].y = 240.0f;
  vertices[1].z = 32768.0f;
  vertices[2].color = 0xffff0000u;
  vertices[2].x = 432.0f;
  vertices[2].y = 240.0f;
  vertices[2].z = 32768.0f;

  sceGuDrawArray(GU_TRIANGLES,
                 GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                 3, 0, vertices);
  printf("sceGuDrawArray emitted\n");
  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  printf("GU list bytes=%d sync=%d %s\n", finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");

  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
