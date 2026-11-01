#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspkernel.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGeUserRam", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* The GE reads any PSP RAM. Vertices, textures and a CLUT in both ARM-visible
   blocks of user RAM go through each path: GPU-sampled in place, copied by the
   CPU, and palette remapped. A rejected draw leaves the clear colour behind, so
   each case reads its pixel. A draw from the 16 MiB ARM hole must be refused
   without taking the console or the next list with it. */
#define K0(address) ((void *)(uintptr_t)(0x80000000u | (address)))
#define STRIDE 512u
#define SIZE 16u

typedef struct { float u, v, x, y, z; } TexVertex;

#define CASES 6u

static const struct {
  const char *name;
  uint32_t texels;
  int mode; /* 0 direct, 1 swizzled, 2 T8 */
  uint32_t color;
  uint16_t expected; /* 5650 keeps red in the low bits. */
} cases[CASES] = {
  { "low-direct", 0x08800000u, 0, 0xff0000ffu, 0x001fu },
  { "low-swizzled", 0x09000000u, 1, 0xffff0000u, 0xf800u },
  { "low-end-direct", 0x09fff000u, 0, 0xff00ff00u, 0x07e0u },
  { "high-direct", 0x0b000000u, 0, 0xffffff00u, 0xffe0u },
  { "high-swizzled", 0x0b800000u, 1, 0xff00ffffu, 0x07ffu },
  { "clut-t8", 0x09800000u, 2, 0xffff00ffu, 0xf81fu },
};
#define CLUT_ADDRESS 0x0b400000u
#define VERTEX_ADDRESS 0x08a00000u
#define COLOR_VERTEX_ADDRESS 0x0bfff000u
#define HOLE_TEXTURE_ADDRESS 0x0a000000u

static uint16_t read_pixel(uint32_t x, uint32_t y)
{
  return *(volatile uint16_t *)(0xa0000000u |
      ((uint32_t)(uintptr_t)sceGeEdramGetAddr() + 2u * (y * STRIDE + x)));
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  VitaMipsGeVertexBasic2D *colored = K0(COLOR_VERTEX_ADDRESS);
  uint32_t index;
  uint32_t passed = 0;
  int sync;

  printf("VitaMips GE user RAM probe\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);

  for (index = 0; index < CASES; index++) {
    uint8_t *bytes = K0(cases[index].texels);
    uint32_t texel;
    if (cases[index].mode == 2) {
      uint32_t *clut = K0(CLUT_ADDRESS);
      for (texel = 0; texel < SIZE * SIZE; texel++)
        bytes[texel] = 7u;
      for (texel = 0; texel < 256u; texel++)
        clut[texel] = 0xff000000u;
      clut[7] = cases[index].color;
      sceKernelDcacheWritebackRange(clut, 1024u);
      sceKernelDcacheWritebackRange(bytes, SIZE * SIZE);
    } else {
      uint32_t *words = (uint32_t *)bytes;
      for (texel = 0; texel < SIZE * SIZE; texel++)
        words[texel] = cases[index].color;
      sceKernelDcacheWritebackRange(words, SIZE * SIZE * 4u);
    }
  }
  {
    TexVertex *vertices = K0(VERTEX_ADDRESS);
    for (index = 0; index < CASES; index++) {
      float x = 40.0f + (float)index * 40.0f;
      vertices[2u * index] = (TexVertex){0.0f, 0.0f, x, 40.0f, 0.0f};
      vertices[2u * index + 1u] =
          (TexVertex){16.0f, 16.0f, x + 32.0f, 72.0f, 0.0f};
    }
    sceKernelDcacheWritebackRange(vertices, 2u * CASES * sizeof(*vertices));
    colored[0] = (VitaMipsGeVertexBasic2D){0xffffffffu, 320.0f, 40.0f, 0.0f};
    colored[1] = (VitaMipsGeVertexBasic2D){0xffffffffu, 352.0f, 72.0f, 0.0f};
    sceKernelDcacheWritebackRange(colored, 2u * sizeof(*colored));

    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_5650, (void *)0, STRIDE);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_BLEND);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuScissor(0, 0, 480, 272);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuClearColor(0xff181008u);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    for (index = 0; index < CASES; index++) {
      int psm = cases[index].mode == 2 ? GU_PSM_T8 : GU_PSM_8888;
      if (cases[index].mode == 2) {
        sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
        sceGuClutLoad(32, K0(CLUT_ADDRESS));
      }
      sceGuTexMode(psm, 0, 0, cases[index].mode == 1);
      sceGuTexImage(0, SIZE, SIZE, SIZE, K0(cases[index].texels));
      sceGuTexFlush();
      sceGuDrawArray(GU_SPRITES,
                     GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                     2, NULL, vertices + 2u * index);
    }
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES,
                   GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   2, NULL, colored);
    sceGuFinish();
    sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  }

  for (index = 0; index < CASES; index++) {
    uint16_t got = read_pixel(56u + index * 40u, 56u);
    if (got == cases[index].expected)
      passed++;
    printf("user-ram %s at %08x got=%04x want=%04x\n", cases[index].name,
           (unsigned)cases[index].texels, got, cases[index].expected);
  }
  {
    uint16_t got = read_pixel(336u, 56u);
    if (got == 0xffffu)
      passed++;
    printf("user-ram vertices at %08x got=%04x want=ffff\n",
           (unsigned)COLOR_VERTEX_ADDRESS, got);
  }
  /* Hole: the draw is refused, the clear stays, and the next list still runs. */
  {
    TexVertex *vertices = K0(VERTEX_ADDRESS);
    uint16_t got;
    sceGuStart(GU_DIRECT, list);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, SIZE, SIZE, SIZE, K0(HOLE_TEXTURE_ADDRESS));
    sceGuTexFlush();
    sceGuDrawArray(GU_SPRITES,
                   GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   2, NULL, vertices);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    got = read_pixel(56u, 56u);
    if (got == cases[0].expected)
      passed++;
    printf("user-ram hole refused got=%04x want=%04x\n", got,
           cases[0].expected);
  }
  printf("user-ram cases=8 passed=%u sync=%d %s\n", (unsigned)passed, sync,
         passed == 8u && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
