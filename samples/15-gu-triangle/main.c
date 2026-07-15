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
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);

  vertices = sceGuGetMemory(3u * sizeof(*vertices));
  vertices[0].color = 0xff0000ffu;
  vertices[0].x = 240.0f;
  vertices[0].y = 32.0f;
  vertices[0].z = 0.0f;
  vertices[1].color = 0xff00ff00u;
  vertices[1].x = 48.0f;
  vertices[1].y = 240.0f;
  vertices[1].z = 0.0f;
  vertices[2].color = 0xffff0000u;
  vertices[2].x = 432.0f;
  vertices[2].y = 240.0f;
  vertices[2].z = 0.0f;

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
