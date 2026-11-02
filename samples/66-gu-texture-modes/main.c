#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGuTextureModes", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* Texture and target paths the fixed programs do not reach on their own: CLUT
   loaded at CLOAD, mip selection, generated UVs, lit and fogged 3D sprites,
   off-screen sizes, generic clears and sampling what the list just drew. */
#define STRIDE 512u
#define RED 0xff0000ffu
#define GREEN 0xff00ff00u
#define BLUE 0xffff0000u
#define WHITE 0xffffffffu
#define OFFSCREEN_OFFSET 0x100000u

typedef struct {
  float u, v;
  uint32_t color;
  float nx, ny, nz;
  float x, y, z;
} Vertex;

static uint32_t failed;
static uint32_t level0[16 * 16] __attribute__((aligned(64)));
static uint32_t level1[8 * 8] __attribute__((aligned(64)));
static uint32_t split[16 * 16] __attribute__((aligned(64)));
static uint32_t palette[16] __attribute__((aligned(64)));
static uint8_t indexed[16 * 16] __attribute__((aligned(64)));

static uint32_t read_pixel(uint32_t x, uint32_t y)
{
  return ((volatile uint32_t *)(0xa0000000u |
      (uint32_t)(uintptr_t)sceGeEdramGetAddr()))[y * STRIDE + x] & 0x00ffffffu;
}

static int near(uint32_t got, uint32_t want, uint32_t tolerance)
{
  uint32_t shift;
  for (shift = 0u; shift < 24u; shift += 8u) {
    int delta = (int)((got >> shift) & 0xffu) - (int)((want >> shift) & 0xffu);
    if ((uint32_t)(delta < 0 ? -delta : delta) > tolerance)
      return 0;
  }
  return 1;
}

static void expect(const char *name, uint32_t x, uint32_t y, uint32_t want,
                   uint32_t tolerance)
{
  uint32_t got = read_pixel(x, y);
  if (!near(got, want, tolerance))
    failed++;
  printf("tex %s (%u,%u) got=%06x want=%06x %s\n", name, (unsigned)x,
         (unsigned)y, (unsigned)got, (unsigned)want,
         near(got, want, tolerance) ? "ok" : "BAD");
}

/* A quad in clip space, centred on a screen position, as a 3D sprite. */
static void sprite_3d(uint32_t px, uint32_t py, float z, float nx, float ny,
                      float nz, int type)
{
  Vertex *v = sceGuGetMemory(2u * sizeof(*v));
  float x0 = ((float)px - 8.0f - 240.0f) / 240.0f;
  float y0 = (136.0f - ((float)py - 8.0f)) / 136.0f;
  float x1 = ((float)px + 8.0f - 240.0f) / 240.0f;
  float y1 = (136.0f - ((float)py + 8.0f)) / 136.0f;
  v[0] = (Vertex){0.0f, 0.0f, WHITE, nx, ny, nz, x0, y0, z};
  v[1] = (Vertex){1.0f, 1.0f, WHITE, nx, ny, nz, x1, y1, z};
  sceGuDrawArray(GU_SPRITES, type, 2, NULL, v);
}

/* A strip with its projected w set, so the mip level can depend on it. */
static void quad_at_w(uint32_t px, uint32_t py, float w)
{
  ScePspFMatrix4 matrix;
  Vertex *v = sceGuGetMemory(4u * sizeof(*v));
  float x0 = ((float)px - 8.0f - 240.0f) / 240.0f * w;
  float y0 = (136.0f - ((float)py - 8.0f)) / 136.0f * w;
  float x1 = ((float)px + 8.0f - 240.0f) / 240.0f * w;
  float y1 = (136.0f - ((float)py + 8.0f)) / 136.0f * w;
  v[0] = (Vertex){0.0f, 0.0f, WHITE, 0.0f, 0.0f, 1.0f, x0, y0, 0.0f};
  v[1] = (Vertex){1.0f, 0.0f, WHITE, 0.0f, 0.0f, 1.0f, x1, y0, 0.0f};
  v[2] = (Vertex){0.0f, 1.0f, WHITE, 0.0f, 0.0f, 1.0f, x0, y1, 0.0f};
  v[3] = (Vertex){1.0f, 1.0f, WHITE, 0.0f, 0.0f, 1.0f, x1, y1, 0.0f};
  memset(&matrix, 0, sizeof(matrix));
  matrix.x.x = matrix.y.y = matrix.z.z = 1.0f;
  matrix.w.w = w;
  sceGuSetMatrix(GU_PROJECTION, &matrix);
  sceGuDrawArray(GU_TRIANGLE_STRIP,
                 GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_NORMAL_32BITF |
                 GU_VERTEX_32BITF | GU_TRANSFORM_3D, 4, NULL, v);
  matrix.w.w = 1.0f;
  sceGuSetMatrix(GU_PROJECTION, &matrix);
}

#define VERTEX_3D (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_NORMAL_32BITF | \
                   GU_VERTEX_32BITF | GU_TRANSFORM_3D)

static const float identity[16] = {
  1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
  0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
};

static void texture_setup(const void *pixels, int format, int size)
{
  sceGuEnable(GU_TEXTURE_2D);
  sceGuTexMode(format, 0, 0, GU_FALSE);
  sceGuTexImage(0, size, size, size, pixels);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  sceGuTexScale(1.0f, 1.0f);
  sceGuTexOffset(0.0f, 0.0f);
}

int main(void)
{
  void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;
  void *edram;
  uint8_t *offscreen;
  uint32_t index;
  int sync;

  printf("VitaMips GU texture modes\n");
  if (sceGuInit() < 0) {
    sceKernelExitGame();
    return 1;
  }
  edram = sceGeEdramGetAddr();
  offscreen = (uint8_t *)edram + OFFSCREEN_OFFSET;
  sceDisplaySetFrameBuf(edram, STRIDE, PSP_DISPLAY_PIXEL_FORMAT_8888,
                        PSP_DISPLAY_SETBUF_IMMEDIATE);
  for (index = 0; index < 16u * 16u; index++) {
    level0[index] = RED;
    split[index] = (index & 15u) < 8u ? RED : BLUE;
    indexed[index] = 3u;
  }
  for (index = 0; index < 8u * 8u; index++)
    level1[index] = GREEN;
  palette[3] = GREEN;
  sceKernelDcacheWritebackRange(level0, sizeof(level0));
  sceKernelDcacheWritebackRange(level1, sizeof(level1));
  sceKernelDcacheWritebackRange(split, sizeof(split));
  sceKernelDcacheWritebackRange(indexed, sizeof(indexed));
  sceKernelDcacheWritebackRange(palette, sizeof(palette));

  /* The palette is read at CLOAD: the green loaded here must survive it turning
     red in memory before the draw. */
  sceGuStart(GU_DIRECT, list);
  sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
  sceGuClutLoad(2, palette);
  sceGuFinish();
  sync = sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
  palette[3] = RED;
  sceKernelDcacheWritebackRange(palette, sizeof(palette));

  sceGuStart(GU_DIRECT, list);
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, STRIDE);
  sceGuDisable(GU_DEPTH_TEST);
  sceGuDisable(GU_CULL_FACE);
  sceGuDisable(GU_BLEND);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuViewport(2048, 2048, 480, 272);
  sceGuScissor(0, 0, 480, 272);
  sceGuEnable(GU_SCISSOR_TEST);
  sceGuShadeModel(GU_SMOOTH);
  sceGuClearColor(0xff404040u);
  sceGuClear(GU_COLOR_BUFFER_BIT);
  sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_VIEW, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_MODEL, (const ScePspFMatrix4 *)identity);
  sceGuSetMatrix(GU_TEXTURE, (const ScePspFMatrix4 *)identity);

  texture_setup(indexed, GU_PSM_T8, 16);
  sprite_3d(20, 20, 0.0f, 0.0f, 0.0f, 1.0f, VERTEX_3D);

  /* A chain with a red base and a green second level. */
  sceGuTexMode(GU_PSM_8888, 1, 0, GU_FALSE);
  sceGuTexImage(0, 16, 16, 16, level0);
  sceGuTexImage(1, 8, 8, 8, level1);
  sceGuTexFilter(GU_NEAREST_MIPMAP_NEAREST, GU_NEAREST);
  sceGuTexLevelMode(GU_TEXTURE_CONST, 1.0f);
  sprite_3d(50, 20, 0.0f, 0.0f, 0.0f, 1.0f, VERTEX_3D);
  sceGuTexLevelMode(GU_TEXTURE_CONST, 0.0f);
  sprite_3d(80, 20, 0.0f, 0.0f, 0.0f, 1.0f, VERTEX_3D);
  sceGuTexLevelMode(GU_TEXTURE_AUTO, 1.0f);
  sprite_3d(110, 20, 0.0f, 0.0f, 0.0f, 1.0f, VERTEX_3D);
  /* Half way between two levels, with a mip filter, mixes them. */
  sceGuTexFilter(GU_LINEAR_MIPMAP_LINEAR, GU_NEAREST);
  sceGuTexLevelMode(GU_TEXTURE_CONST, 0.5f);
  sprite_3d(290, 20, 0.0f, 0.0f, 0.0f, 1.0f, VERTEX_3D);
  /* SLOPE reads 1 + log2(slope) + log2(w): level 0 at w 1, level 1 at w 2. */
  sceGuTexFilter(GU_NEAREST_MIPMAP_NEAREST, GU_NEAREST);
  sceGuTexLevelMode(GU_TEXTURE_SLOPE, 0.0f);
  sceGuTexSlope(0.5f);
  quad_at_w(320, 20, 1.0f);
  quad_at_w(350, 20, 2.0f);
  /* A sprite reaches the shader in screen space and still has to know its w. */
  {
    ScePspFMatrix4 matrix;
    Vertex *v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (Vertex){0.0f, 0.0f, WHITE, 0.0f, 0.0f, 1.0f,
                    (372.0f - 240.0f) / 120.0f, (136.0f - 12.0f) / 68.0f, 0.0f};
    v[1] = (Vertex){1.0f, 1.0f, WHITE, 0.0f, 0.0f, 1.0f,
                    (388.0f - 240.0f) / 120.0f, (136.0f - 28.0f) / 68.0f, 0.0f};
    memset(&matrix, 0, sizeof(matrix));
    matrix.x.x = matrix.y.y = matrix.z.z = 1.0f;
    matrix.w.w = 2.0f;
    sceGuSetMatrix(GU_PROJECTION, &matrix);
    sceGuDrawArray(GU_SPRITES, VERTEX_3D, 2, NULL, v);
    matrix.w.w = 1.0f;
    sceGuSetMatrix(GU_PROJECTION, &matrix);
  }
  /* A line in depth, w 1 to 4, with its level just under one half at w 2^0.5: half
     way across the screen w is 1.6 and the base level shows. Interpolating w
     itself would give 2.5 and the next level. */
  {
    ScePspFMatrix4 matrix;
    Vertex *v = sceGuGetMemory(2u * sizeof(*v));
    float y = (136.0f - 70.5f) / 136.0f;
    v[0] = (Vertex){0.5f, 0.5f, WHITE, 0.0f, 0.0f, 1.0f,
                    (400.0f - 240.0f) / 240.0f, y, 0.0f};
    v[1] = (Vertex){0.5f, 0.5f, WHITE, 0.0f, 0.0f, 1.0f,
                    (460.0f - 240.0f) / 240.0f * 4.0f, y * 4.0f, 1.0f};
    memset(&matrix, 0, sizeof(matrix));
    matrix.x.x = matrix.y.y = matrix.z.z = matrix.w.w = 1.0f;
    matrix.z.w = 3.0f;
    sceGuTexSlope(0.3535534f);
    sceGuSetMatrix(GU_PROJECTION, &matrix);
    sceGuDrawArray(GU_LINES, VERTEX_3D, 2, NULL, v);
    matrix.z.w = 0.0f;
    sceGuSetMatrix(GU_PROJECTION, &matrix);
  }
  sceGuTexLevelMode(GU_TEXTURE_AUTO, 0.0f);

  /* Generated UVs: left half red, right half blue, clamped. */
  texture_setup(split, GU_PSM_8888, 16);
  sceGuEnable(GU_LIGHT0);
  {
    ScePspFVector3 dir = {0.0f, 0.0f, 1.0f};
    sceGuLight(0, GU_DIRECTIONAL, GU_DIFFUSE, &dir);
    sceGuLightColor(0, GU_DIFFUSE, WHITE);
    sceGuTexMapMode(GU_ENVIRONMENT_MAP, 0, 0);
    /* u = (1 + L.N) / 2: this normal faces the light, so u = 1 and blue. */
    sprite_3d(140, 20, 0.0f, 0.0f, 0.0f, 1.0f, VERTEX_3D);
    /* And this one faces away, so u = 0 and red. */
    sprite_3d(170, 20, 0.0f, 0.0f, 0.0f, -1.0f, VERTEX_3D);
  }
  sceGuDisable(GU_LIGHT0);
  /* The normal as texture coordinates, through the texture matrix. */
  sceGuTexMapMode(GU_TEXTURE_MATRIX, 0, 0);
  sceGuTexProjMapMode(GU_NORMALIZED_NORMAL);
  /* q is n.z through this matrix: u = 0.6 / 0.8 lands in the blue half. */
  sprite_3d(200, 20, 0.0f, 0.6f, 0.0f, 0.8f, VERTEX_3D);
  sprite_3d(230, 20, 0.0f, 0.0f, 0.0f, 1.0f, VERTEX_3D);
  sceGuTexProjMapMode(GU_POSITION);
  sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0);

  /* A lit sprite: scene ambient over a white ambient material, no texture. */
  sceGuDisable(GU_TEXTURE_2D);
  sceGuEnable(GU_LIGHTING);
  sceGuAmbient(0xff404040u);
  sceGuModelColor(0u, WHITE, 0u, 0u);
  sprite_3d(20, 50, 0.0f, 0.0f, 0.0f, 1.0f, VERTEX_3D);
  sceGuDisable(GU_LIGHTING);

  /* Flat with a point light above the last corner: that corner's colour fills the
     triangle, where a shader would dim the far corners to about a third. */
  sceGuEnable(GU_LIGHTING);
  sceGuEnable(GU_LIGHT0);
  sceGuAmbient(0xff000000u);
  sceGuModelColor(0u, 0u, WHITE, 0u);
  {
    ScePspFVector3 above = {0.0f, -0.7f, 0.2f};
    Vertex *v = sceGuGetMemory(3u * sizeof(*v));
    sceGuLight(0, GU_POINTLIGHT, GU_DIFFUSE, &above);
    sceGuLightColor(0, GU_DIFFUSE, WHITE);
    sceGuLightAtt(0, 1.0f, 0.0f, 0.0f);
    v[0] = (Vertex){0.0f, 0.0f, WHITE, 0.0f, 0.0f, 1.0f, -0.2f, -0.2f, 0.0f};
    v[1] = (Vertex){0.0f, 0.0f, WHITE, 0.0f, 0.0f, 1.0f, 0.2f, -0.2f, 0.0f};
    v[2] = (Vertex){0.0f, 0.0f, WHITE, 0.0f, 0.0f, 1.0f, 0.0f, -0.7f, 0.0f};
    sceGuShadeModel(GU_FLAT);
    sceGuDrawArray(GU_TRIANGLES, VERTEX_3D, 3, NULL, v);
    sceGuShadeModel(GU_SMOOTH);
  }
  sceGuDisable(GU_LIGHT0);
  sceGuDisable(GU_LIGHTING);

  /* A fogged sprite: at eye z -0.5 with fog 0..1 it is half way to the colour. */
  sceGuEnable(GU_FOG);
  sceGuFog(0.0f, 1.0f, 0xff000000u);
  sceGuColor(WHITE);
  sprite_3d(50, 50, -0.5f, 0.0f, 0.0f, 1.0f, VERTEX_3D);
  sceGuDisable(GU_FOG);

  /* A textured sprite interpolates its UVs across both halves. */
  texture_setup(split, GU_PSM_8888, 16);
  sprite_3d(80, 50, 0.0f, 0.0f, 0.0f, 1.0f, VERTEX_3D);
  sceGuDisable(GU_TEXTURE_2D);

  /* A clear drawn by triangles writes colour without the depth test. */
  {
    VitaMipsGeVertexBasic2D *v = sceGuGetMemory(3u * sizeof(*v));
    v[0] = (VitaMipsGeVertexBasic2D){0xffff00ffu, 110.0f, 40.0f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){0xffff00ffu, 150.0f, 40.0f, 0.0f};
    v[2] = (VitaMipsGeVertexBasic2D){0xffff00ffu, 110.0f, 80.0f, 0.0f};
    sceGuSendCommandi(0xd3, 1 | (1 << 8));
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF |
                   GU_TRANSFORM_2D, 3, NULL, v);
    sceGuSendCommandi(0xd3, 0);
  }

  /* An antialiased line a quarter pixel off the row: coverage 64 of 255 as alpha. */
  {
    VitaMipsGeVertexBasic2D *v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (VitaMipsGeVertexBasic2D){WHITE, 300.0f, 60.25f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){WHITE, 340.0f, 60.25f, 0.0f};
    sceGuEnable(GU_LINE_SMOOTH);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0u, 0u);
    sceGuDrawArray(GU_LINES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   2, NULL, v);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_LINE_SMOOTH);
  }

  /* An off-screen surface twice as wide as the screen, drawn at its far corner,
     and sampled in the same list. */
  sceGuDrawBuffer(GU_PSM_5650, (void *)OFFSCREEN_OFFSET, 1024);
  sceGuOffset(0, 0);
  sceGuScissor(0, 0, 1024, 512);
  sceGuSendCommandi(0x15, 0);
  sceGuSendCommandi(0x16, (511 << 10) | 1023);
  {
    VitaMipsGeVertexBasic2D *v = sceGuGetMemory(4u * sizeof(*v));
    v[0] = (VitaMipsGeVertexBasic2D){BLUE, 0.0f, 0.0f, 0.0f};
    v[1] = (VitaMipsGeVertexBasic2D){BLUE, 1024.0f, 512.0f, 0.0f};
    v[2] = (VitaMipsGeVertexBasic2D){GREEN, 700.0f, 400.0f, 0.0f};
    v[3] = (VitaMipsGeVertexBasic2D){GREEN, 716.0f, 416.0f, 0.0f};
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF |
                   GU_TRANSFORM_2D, 4, NULL, v);
  }
  sceGuDrawBuffer(GU_PSM_8888, (void *)0, STRIDE);
  sceGuOffset(2048 - 240, 2048 - 136);
  sceGuScissor(0, 0, 480, 272);
  sceGuSendCommandi(0x16, (271 << 10) | 479);
  sceGuEnable(GU_TEXTURE_2D);
  sceGuTexMode(GU_PSM_5650, 0, 0, GU_FALSE);
  /* Textures stop at 512: this is a window over the right half of the surface. */
  sceGuTexImage(0, 512, 512, 1024, offscreen + 512u * 2u);
  sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
  sceGuTexFilter(GU_NEAREST, GU_NEAREST);
  sceGuTexScale(1.0f, 1.0f);
  {
    typedef struct { float u, v, x, y, z; } TV;
    TV *v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (TV){188.0f, 400.0f, 200.0f, 40.0f, 0.0f};
    v[1] = (TV){204.0f, 416.0f, 216.0f, 56.0f, 0.0f};
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF |
                   GU_TRANSFORM_2D, 2, NULL, v);
    v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (TV){16.0f, 16.0f, 230.0f, 40.0f, 0.0f};
    v[1] = (TV){32.0f, 32.0f, 246.0f, 56.0f, 0.0f};
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF |
                   GU_TRANSFORM_2D, 2, NULL, v);
    /* One filter covers a strided texture: magnified across the green edge at
       u 188, linear lands half way between green and blue. */
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (TV){186.0f, 404.0f, 260.0f, 40.0f, 0.0f};
    v[1] = (TV){190.0f, 408.0f, 276.0f, 56.0f, 0.0f};
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF |
                   GU_TRANSFORM_2D, 2, NULL, v);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    /* GXM cannot repeat a strided texture, so this one takes the copy path. */
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    v = sceGuGetMemory(2u * sizeof(*v));
    v[0] = (TV){700.0f, 400.0f, 300.0f, 40.0f, 0.0f};
    v[1] = (TV){716.0f, 416.0f, 316.0f, 56.0f, 0.0f};
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF |
                   GU_TRANSFORM_2D, 2, NULL, v);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
  }

  sceGuFinish();
  sync |= sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

  expect("clut-at-load", 20, 20, 0x00ff00u, 0u);
  expect("lod-const-1", 50, 20, 0x00ff00u, 0u);
  expect("lod-const-0", 80, 20, 0x0000ffu, 0u);
  expect("lod-auto-bias", 110, 20, 0x00ff00u, 0u);
  expect("env-facing", 140, 20, 0xff0000u, 0u);
  expect("env-away", 170, 20, 0x0000ffu, 0u);
  expect("normal-uv-x", 200, 20, 0xff0000u, 0u);
  expect("normal-uv-z", 230, 20, 0x0000ffu, 0u);
  expect("lit-sprite", 20, 50, 0x404040u, 1u);
  expect("fog-sprite", 50, 50, 0x808080u, 4u);
  expect("textured-sprite-left", 76, 50, 0x0000ffu, 0u);
  expect("textured-sprite-right", 84, 50, 0xff0000u, 0u);
  expect("generic-clear", 120, 50, 0xff00ffu, 0u);
  expect("aa-line", 320, 60, 0x707070u, 3u);
  expect("lod-const-mix", 290, 20, 0x008080u, 0x20u);
  expect("lod-slope-w1", 320, 20, 0x0000ffu, 0u);
  expect("lod-slope-w2", 350, 20, 0x00ff00u, 0u);
  expect("lod-slope-sprite-w2", 380, 20, 0x00ff00u, 0u);
  expect("lod-slope-line", 430, 70, 0x0000ffu, 0u);
  expect("flat-point-far", 200, 168, 0xffffffu, 2u);
  expect("flat-point-near", 240, 220, 0xffffffu, 2u);
  expect("rtt-far-corner", 208, 48, 0x00ff00u, 0u);
  expect("rtt-background", 238, 48, 0xff0000u, 0u);
  expect("strided-linear", 268, 48, 0x808000u, 0x30u);
  expect("strided-repeat", 308, 48, 0x00ff00u, 0u);

  printf("texture-modes failed=%u sync=%d %s\n", (unsigned)failed, sync,
         failed == 0u && sync == PSP_GE_LIST_DONE ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
