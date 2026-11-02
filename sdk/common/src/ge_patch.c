#include <vitamips/ge_patch.h>

#include <math.h>
#include <string.h>

typedef struct CurveSample {
  uint32_t first;
  float weight[4];
  float slope[4];
  float local;
} CurveSample;

static void bezier_sample(uint32_t index, uint32_t tess, uint32_t patches,
                          CurveSample *sample)
{
  uint32_t patch = index / tess;
  float t;
  float s;
  if (patch >= patches)
    patch = patches - 1u;
  t = (float)(index - patch * tess) / (float)tess;
  s = 1.0f - t;
  sample->first = patch * 3u;
  sample->local = t;
  sample->weight[0] = s * s * s;
  sample->weight[1] = 3.0f * s * s * t;
  sample->weight[2] = 3.0f * s * t * t;
  sample->weight[3] = t * t * t;
  sample->slope[0] = -3.0f * s * s;
  sample->slope[1] = 3.0f * s * s - 6.0f * s * t;
  sample->slope[2] = 6.0f * s * t - 3.0f * t * t;
  sample->slope[3] = 3.0f * t * t;
}

/* Knot i of a cubic spline with unit spacing: point j spans knots j..j+4, so the
   four points around patch p are p..p+3 over knots p+3..p+4. An open edge repeats
   its end knot four times. Bit 0 opens the start, bit 1 the end. */
static float spline_knot(int32_t i, int32_t patches, uint32_t type)
{
  if ((type & 1u) != 0u && i < 3)
    return 0.0f;
  if ((type & 2u) != 0u && i > patches + 3)
    return (float)patches;
  return (float)(i - 3);
}

static float ratio(float top, float bottom)
{
  return bottom != 0.0f ? top / bottom : 0.0f;
}

/* Cox-de Boor: point j's basis of the given degree at t, in the span of patch. */
static float spline_basis(int32_t j, int32_t degree, float t, int32_t patch,
                          int32_t patches, uint32_t type)
{
  if (degree == 0)
    return j == patch + 3 ? 1.0f : 0.0f;
  return ratio(t - spline_knot(j, patches, type),
               spline_knot(j + degree, patches, type) -
                   spline_knot(j, patches, type)) *
             spline_basis(j, degree - 1, t, patch, patches, type) +
         ratio(spline_knot(j + degree + 1, patches, type) - t,
               spline_knot(j + degree + 1, patches, type) -
                   spline_knot(j + 1, patches, type)) *
             spline_basis(j + 1, degree - 1, t, patch, patches, type);
}

static void spline_sample(uint32_t index, uint32_t tess, uint32_t patches,
                          uint32_t type, CurveSample *sample)
{
  int32_t count = (int32_t)patches;
  uint32_t patch = index / tess;
  float t;
  int32_t i;
  if (patch >= patches)
    patch = patches - 1u;
  sample->first = patch;
  sample->local = (float)(index - patch * tess) / (float)tess;
  t = sample->local + (float)patch;
  for (i = 0; i < 4; i++) {
    int32_t j = (int32_t)patch + i;
    sample->weight[i] = spline_basis(j, 3, t, (int32_t)patch, count, type);
    sample->slope[i] =
        ratio(3.0f, spline_knot(j + 3, count, type) -
                        spline_knot(j, count, type)) *
            spline_basis(j, 2, t, (int32_t)patch, count, type) -
        ratio(3.0f, spline_knot(j + 4, count, type) -
                        spline_knot(j + 1, count, type)) *
            spline_basis(j + 1, 2, t, (int32_t)patch, count, type);
  }
}

static void curve_sample(int spline, uint32_t index, uint32_t tess,
                         uint32_t patches, uint32_t type, CurveSample *sample)
{
  if (spline)
    spline_sample(index, tess, patches, type, sample);
  else
    bezier_sample(index, tess, patches, sample);
}

int vitamips_ge_patch_grid(const VitaMipsGeVertex *control, uint32_t points_u,
                           uint32_t points_v, int spline, uint32_t type_u,
                           uint32_t type_v, uint32_t tess_u, uint32_t tess_v,
                           int has_uv, int facing, VitaMipsGeVertex *output,
                           uint32_t capacity, uint32_t *nu, uint32_t *nv)
{
  uint32_t patches_u;
  uint32_t patches_v;
  uint32_t iu;
  uint32_t iv;
  if (!control || !output || !nu || !nv || points_u < 4u || points_v < 4u)
    return -1;
  /* A division of zero draws like one. */
  tess_u = tess_u ? tess_u : 1u;
  tess_v = tess_v ? tess_v : 1u;
  patches_u = spline ? points_u - 3u : (points_u - 1u) / 3u;
  patches_v = spline ? points_v - 3u : (points_v - 1u) / 3u;
  *nu = patches_u * tess_u + 1u;
  *nv = patches_v * tess_v + 1u;
  if (*nu > capacity / *nv)
    return -1;
  for (iv = 0u; iv < *nv; iv++) {
    CurveSample v;
    curve_sample(spline, iv, tess_v, patches_v, type_v, &v);
    for (iu = 0u; iu < *nu; iu++) {
      CurveSample u;
      VitaMipsGeVertex *out = &output[iv * *nu + iu];
      float tangent_u[3] = {0.0f, 0.0f, 0.0f};
      float tangent_v[3] = {0.0f, 0.0f, 0.0f};
      float color[4] = {0.0f, 0.0f, 0.0f, 0.0f};
      float length;
      uint32_t r;
      uint32_t c;
      uint32_t channel;
      curve_sample(spline, iu, tess_u, patches_u, type_u, &u);
      memset(out, 0, sizeof(*out));
      out->fog = 1.0f;
      out->w = 1.0f;
      for (r = 0u; r < 4u; r++) {
        for (c = 0u; c < 4u; c++) {
          const VitaMipsGeVertex *point =
              &control[(v.first + r) * points_u + u.first + c];
          float w = v.weight[r] * u.weight[c];
          float du = v.weight[r] * u.slope[c];
          float dv = v.slope[r] * u.weight[c];
          out->x += w * point->x;
          out->y += w * point->y;
          out->z += w * point->z;
          out->u += w * point->u;
          out->v += w * point->v;
          tangent_u[0] += du * point->x;
          tangent_u[1] += du * point->y;
          tangent_u[2] += du * point->z;
          tangent_v[0] += dv * point->x;
          tangent_v[1] += dv * point->y;
          tangent_v[2] += dv * point->z;
          for (channel = 0u; channel < 4u; channel++)
            color[channel] +=
                w * (float)((point->color >> (channel * 8u)) & 0xffu);
        }
      }
      if (!has_uv) {
        out->u = u.local;
        out->v = v.local;
      }
      for (channel = 0u; channel < 4u; channel++) {
        float value = color[channel] + 0.5f;
        uint32_t byte = value <= 0.0f ? 0u : value >= 255.0f ? 255u :
                                                               (uint32_t)value;
        out->color |= byte << (channel * 8u);
      }
      out->nx = tangent_u[1] * tangent_v[2] - tangent_u[2] * tangent_v[1];
      out->ny = tangent_u[2] * tangent_v[0] - tangent_u[0] * tangent_v[2];
      out->nz = tangent_u[0] * tangent_v[1] - tangent_u[1] * tangent_v[0];
      length = sqrtf(out->nx * out->nx + out->ny * out->ny + out->nz * out->nz);
      if (length > 0.0f) {
        float scale = (facing ? -1.0f : 1.0f) / length;
        out->nx *= scale;
        out->ny *= scale;
        out->nz *= scale;
      } else {
        out->nz = 1.0f;
      }
    }
  }
  return 0;
}
