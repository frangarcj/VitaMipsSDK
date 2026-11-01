#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuFlatShade", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* GU_FLAT colours a primitive from its last vertex. Each flat primitive here
   has a distinct last colour, so a Gouraud result cannot match by accident, and
   a GU_SMOOTH triangle shows the control still interpolates. 5650 keeps red in
   the low bits. */
#define STRIDE 512u
#define RED 0xff0000ffu
#define GREEN 0xff00ff00u
#define BLUE 0xffff0000u
#define WHITE 0xffffffffu

typedef VitaMipsGeVertexBasic2D Vertex;

static const float identity[16] = {
  1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
  0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
};

static uint16_t read_pixel(uint32_t x, uint32_t y)
{
  return *(volatile uint16_t *)(0xa0000000u |
      ((uint32_t)(uintptr_t)sceGeEdramGetAddr() + 2u * (y * STRIDE + x)));
}

static void draw(int primitive, int count, int vtype, const Vertex *source)
{
  Vertex *copy = sceGuGetMemory((unsigned)count * sizeof(*copy));
  int index;
  for (index = 0; index < count; index++)
    copy[index] = source[index];
  sceGuDrawArray(primitive, GU_COLOR_8888 | GU_VERTEX_32BITF | vtype, count,
                 NULL, copy);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  static const Vertex triangle[3] = {
    {RED, 20.0f, 20.0f, 0.0f}, {GREEN, 80.0f, 20.0f, 0.0f},
    {BLUE, 50.0f, 80.0f, 0.0f}
  };
  /* Strip triangles end in WHITE and then BLUE; fan triangles likewise. */
  static const Vertex strip[4] = {
    {RED, 100.0f, 20.0f, 0.0f}, {GREEN, 100.0f, 80.0f, 0.0f},
    {WHITE, 160.0f, 20.0f, 0.0f}, {BLUE, 160.0f, 80.0f, 0.0f}
  };
  static const Vertex fan[4] = {
    {RED, 180.0f, 20.0f, 0.0f}, {GREEN, 240.0f, 20.0f, 0.0f},
    {WHITE, 240.0f, 80.0f, 0.0f}, {BLUE, 180.0f, 80.0f, 0.0f}
  };
  static const Vertex smooth[3] = {
    {RED, 260.0f, 20.0f, 0.0f}, {GREEN, 320.0f, 20.0f, 0.0f},
    {BLUE, 290.0f, 80.0f, 0.0f}
  };
  static const Vertex line[2] = {
    {RED, 20.0f, 100.0f, 0.0f}, {BLUE, 120.0f, 100.0f, 0.0f}
  };
  /* The same flat rule after a real 3D transform. */
  static const Vertex projected[3] = {
    {RED, -0.2f, -0.2f, 0.0f}, {GREEN, 0.2f, -0.2f, 0.0f},
    {BLUE, 0.0f, -0.6f, 0.0f}
  };
  static const struct {
    const char *name;
    uint32_t x, y;
    uint16_t expected;
  } probes[6] = {
    { "triangle", 50, 40, 0xf800u }, { "strip-first", 115, 35, 0xffffu },
    { "strip-second", 145, 65, 0xf800u }, { "fan-first", 225, 35, 0xffffu },
    { "fan-second", 195, 65, 0xf800u }, { "projected", 240, 190, 0xf800u },
  };
  uint32_t passed = 0;
  uint32_t index;
  uint16_t got;
  int sync;

  printf("VitaMips GU flat shading\n");
  if (sceGuInit() < 0) {
    printf("sceGuInit failed\n");
    sceKernelExitGame();
    return 1;
  }
  sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE,
                        PSP_DISPLAY_PIXEL_FORMAT_565,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_5650, (void *)0, STRIDE);
  sceGuDisable(GU_TEXTURE_2D);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuClearColor(0xff181008u);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)identity);

  sceGuShadeModel(GU_FLAT);
  draw(GU_TRIANGLES, 3, GU_TRANSFORM_2D, triangle);
  draw(GU_TRIANGLE_STRIP, 4, GU_TRANSFORM_2D, strip);
  draw(GU_TRIANGLE_FAN, 4, GU_TRANSFORM_2D, fan);
  draw(GU_LINES, 2, GU_TRANSFORM_2D, line);
  draw(GU_TRIANGLES, 3, GU_TRANSFORM_3D, projected);
  sceGuShadeModel(GU_SMOOTH);
  draw(GU_TRIANGLES, 3, GU_TRANSFORM_2D, smooth);
  sceGuFinish();
  sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

  for (index = 0; index < 6u; index++) {
    got = read_pixel(probes[index].x, probes[index].y);
    passed += got == probes[index].expected;
    printf("flat-shade %s got=%04x want=%04x\n", probes[index].name, got,
           probes[index].expected);
  }
  /* The line's start is RED under Gouraud and its last colour when flat. */
  got = read_pixel(30u, 100u);
  passed += got == 0xf800u;
  printf("flat-shade line got=%04x want=f800\n", got);
  /* Control: the middle of a smooth triangle is no single vertex colour. */
  got = read_pixel(290u, 40u);
  printf("flat-shade smooth-control got=%04x\n", got);
  if (got == 0xf800u || got == 0x07e0u || got == 0x001fu)
    passed = 0;

  printf("flat-shade cases=7 passed=%u sync=%d %s\n", (unsigned)passed, sync,
         passed == 7u && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
