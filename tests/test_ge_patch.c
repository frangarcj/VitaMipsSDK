#include <vitamips/ge_patch.h>
#include <vitamips/ge_transform.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

static int close_to(float a, float b)
{
  return fabsf(a - b) < 0.001f;
}

int main(void)
{
  static VitaMipsGeVertex control[7u * 4u];
  static VitaMipsGeVertex grid[1024];
  uint32_t nu = 0u;
  uint32_t nv = 0u;
  uint32_t r;
  uint32_t c;

  /* A flat Bezier patch on a regular grid: position is linear in u and v, the
     corners are the control corners, and the normal is the plane's. */
  for (r = 0u; r < 4u; r++) {
    for (c = 0u; c < 4u; c++) {
      VitaMipsGeVertex *v = &control[r * 4u + c];
      memset(v, 0, sizeof(*v));
      v->x = (float)c;
      v->y = (float)r;
      v->u = (float)c / 3.0f;
      v->v = (float)r / 3.0f;
      v->color = 0xff102030u;
    }
  }
  CHECK(vitamips_ge_patch_grid(control, 4u, 4u, 0, 0u, 0u, 3u, 3u, 1, 0, grid,
                               1024u, &nu, &nv) == 0);
  CHECK(nu == 4u && nv == 4u);
  CHECK(close_to(grid[0].x, 0.0f) && close_to(grid[15].x, 3.0f));
  CHECK(close_to(grid[5].x, 1.0f) && close_to(grid[5].y, 1.0f));
  CHECK(close_to(grid[15].u, 1.0f) && grid[5].color == 0xff102030u);
  CHECK(close_to(fabsf(grid[5].nz), 1.0f));
  {
    float normal = grid[5].nz;
    CHECK(vitamips_ge_patch_grid(control, 4u, 4u, 0, 0u, 0u, 3u, 3u, 1, 1, grid,
                                 1024u, &nu, &nv) == 0);
    CHECK(close_to(grid[5].nz, -normal));
  }
  CHECK(vitamips_ge_patch_grid(control, 4u, 4u, 0, 0u, 0u, 3u, 3u, 0, 0, grid,
                               1024u, &nu, &nv) == 0);
  CHECK(close_to(grid[15].u, 1.0f) && close_to(grid[5].u, 1.0f / 3.0f));
  /* Two points short of a patch, or no room, are refused. */
  CHECK(vitamips_ge_patch_grid(control, 3u, 4u, 0, 0u, 0u, 3u, 3u, 1, 0, grid,
                               1024u, &nu, &nv) < 0);
  CHECK(vitamips_ge_patch_grid(control, 4u, 4u, 0, 0u, 0u, 3u, 3u, 1, 0, grid,
                               15u, &nu, &nv) < 0);

  /* A cubic spline's basis sums to one everywhere, for every edge type, so a
     constant surface stays constant; and an open edge interpolates its end. */
  for (r = 0u; r < 4u; r++) {
    for (c = 0u; c < 7u; c++) {
      VitaMipsGeVertex *v = &control[r * 7u + c];
      memset(v, 0, sizeof(*v));
      v->x = 5.0f;
      v->y = (float)c;
    }
  }
  for (c = 0u; c < 4u; c++) {
    uint32_t i;
    CHECK(vitamips_ge_patch_grid(control, 7u, 4u, 1, c, 3u, 4u, 2u, 0, 0, grid,
                                 1024u, &nu, &nv) == 0);
    CHECK(nu == 4u * 4u + 1u && nv == 3u);
    for (i = 0u; i < nu * nv; i++)
      CHECK(close_to(grid[i].x, 5.0f));
  }
  /* Type 3 opens both edges: y runs exactly from the first to the last point. */
  CHECK(vitamips_ge_patch_grid(control, 7u, 4u, 1, 3u, 3u, 4u, 2u, 0, 0, grid,
                               1024u, &nu, &nv) == 0);
  CHECK(close_to(grid[0].y, 0.0f) && close_to(grid[nu - 1u].y, 6.0f));
  /* Closed edges do not reach the end points. */
  CHECK(vitamips_ge_patch_grid(control, 7u, 4u, 1, 0u, 3u, 4u, 2u, 0, 0, grid,
                               1024u, &nu, &nv) == 0);
  CHECK(grid[0].y > 0.5f && grid[nu - 1u].y < 5.5f);

  /* Bounding box: culled only when all points are outside one plane. */
  {
    VitaMipsGeState state;
    VitaMipsGeVertex box[2];
    vitamips_ge_state_init(&state);
    memset(box, 0, sizeof(box));
    box[0].x = 2.0f;
    box[1].x = 3.0f;
    CHECK(!vitamips_ge_bounding_box_visible(&state, box, 2u));
    box[0].x = -2.0f;
    CHECK(vitamips_ge_bounding_box_visible(&state, box, 2u));
    box[0].x = 0.0f;
    box[1].x = 0.0f;
    CHECK(vitamips_ge_bounding_box_visible(&state, box, 2u));
  }

  puts("ok: GE curves and bounding box");
  return 0;
}
