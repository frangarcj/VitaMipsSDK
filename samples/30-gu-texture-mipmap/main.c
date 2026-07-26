#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>
#include <psputils.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuTextureMipmap", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

typedef struct TextureVertex {
  uint16_t u;
  uint16_t v;
  uint32_t color;
  int16_t x;
  int16_t y;
  int16_t z;
  uint16_t padding;
} TextureVertex;

_Static_assert(sizeof(TextureVertex) == 16, "PSP textured vertex stride");

static uint32_t mip0[64 * 64] __attribute__((aligned(64)));
static uint32_t mip1[32 * 32] __attribute__((aligned(64)));

static const TextureVertex sprites[4] __attribute__((aligned(16))) = {
  {0,  0, 0xffffffffu,  40,  36, 32767, 0},
  {64, 64, 0xffffffffu, 240, 236, 32767, 0},
  {0,  0, 0xffffffffu, 360, 120, 32767, 0},
  {64, 64, 0xffffffffu, 376, 136, 32767, 0}
};

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  uint32_t index;
  int finish_bytes;
  int sync_result;

  for (index = 0u; index < 64u * 64u; index++)
    mip0[index] = 0xff0000ffu;
  for (index = 0u; index < 32u * 32u; index++)
    mip1[index] = 0xff00ff00u;
  sceKernelDcacheWritebackRange(mip0, sizeof(mip0));
  sceKernelDcacheWritebackRange(mip1, sizeof(mip1));

  printf("VitaMips GU two-level RGBA8888 mipmap\n");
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

  sceGuTexMode(GU_PSM_8888, 1, 0, 0);
  sceGuTexImage(0, 64, 64, 64, mip0);
  sceGuTexImage(1, 32, 32, 32, mip1);
  sceGuTexLevelMode(GU_TEXTURE_AUTO, 0.0f);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
  sceGuTexFilter(GU_NEAREST_MIPMAP_NEAREST, GU_NEAREST);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuEnable(GU_TEXTURE_2D);
  sceGuDrawArray(GU_SPRITES,
                 GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT |
                     GU_TRANSFORM_2D,
                 4, NULL, sprites);

  finish_bytes = sceGuFinish();
  sync_result = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  /* Publish the drawn buffer like any correct PSP program - the display
     controller only ever shows what was last explicitly published. */
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), 512,
                       PSP_DISPLAY_PIXEL_FORMAT_565,
                       PSP_DISPLAY_SETBUF_IMMEDIATE);
  printf("GU mipmap bytes=%d sync=%d %s\n", finish_bytes, sync_result,
         sync_result == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
