#include <vitamips/ge_primitive.h>

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static VitaMipsGeVertex vertex(uint32_t value)
{
  return (VitaMipsGeVertex){
      0xff000000u | value, (float)value, (float)(value + 10u),
      (float)(value + 20u), (float)(value + 30u), (float)(value + 40u),
      0.0f, 0.0f, 1.0f};
}

static void expect_vertex(const VitaMipsGeVertex *actual,
                          uint32_t value)
{
  assert(actual->color == (0xff000000u | value));
  assert(actual->x == (float)value);
  assert(actual->y == (float)(value + 10u));
  assert(actual->z == (float)(value + 20u));
  assert(actual->u == (float)(value + 30u));
  assert(actual->v == (float)(value + 40u));
}

static void test_native_topologies(void)
{
  VitaMipsGeVertex input[5];
  VitaMipsGeVertex output[30];
  uint32_t type;
  uint32_t count;
  uint32_t index;

  for (index = 0u; index < 5u; index++)
    input[index] = vertex(index + 1u);
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_POINTS, 1,
                                     input, 5u, output, 30u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 30u);
  assert(output[0].x == 2.0f && output[0].y == 12.0f);
  expect_vertex(&output[29], 5u);

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_LINES, 1,
                                     input, 5u, output, 30u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 12u);

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_TRIANGLES, 1,
                                     input, 5u, output, 16u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 3u);

  assert(vitamips_ge_primitive_lower(
             VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP, 0,
             input, 5u, output, 16u, &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP && count == 5u);
  assert(vitamips_ge_primitive_lower(
             VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN, 0,
             input, 5u, output, 16u, &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN && count == 5u);
}

static void test_line_strip(void)
{
  VitaMipsGeVertex input[4] = {
    vertex(1u), vertex(2u), vertex(3u), vertex(4u)
  };
  VitaMipsGeVertex output[18];
  uint32_t type;
  uint32_t count;

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_LINE_STRIP, 1,
                                     input, 4u, output, 18u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 18u);
  expect_vertex(&output[2], 1u);
  expect_vertex(&output[8], 2u);
  expect_vertex(&output[14], 3u);
}

static void test_clipped_line_strip_capacity(void)
{
  VitaMipsGeVertex input[VITAMIPS_GE_MAX_PROJECTED_VERTICES - 2u];
  VitaMipsGeVertex output[VITAMIPS_GE_MAX_LOWERED_VERTICES];
  uint32_t type;
  uint32_t count;
  uint32_t index;
  for (index = 0u; index < VITAMIPS_GE_MAX_PROJECTED_VERTICES - 2u;
       index++)
    input[index] = vertex(index);
  assert(vitamips_ge_primitive_lower(
             VITAMIPS_GE_PRIMITIVE_LINES, 1, input,
             VITAMIPS_GE_MAX_PROJECTED_VERTICES - 2u,
             output, VITAMIPS_GE_MAX_LOWERED_VERTICES,
             &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES);
  assert(count == (VITAMIPS_GE_MAX_PROJECTED_VERTICES - 2u) * 3u);
}

static void test_sprite_uses_second_vertex_attributes(void)
{
  VitaMipsGeVertex input[3] = {
    {0x01020304u, 10.0f, 20.0f, 30.0f, 2.0f, 3.0f, 0.0f, 0.0f, 1.0f},
    {0xaabbccddu, 40.0f, 60.0f, 70.0f, 6.0f, 7.0f, 0.0f, 0.0f, 1.0f},
    vertex(99u)
  };
  VitaMipsGeVertex output[6];
  static const float expected_x[6] = {40, 40, 10, 10, 40, 10};
  static const float expected_y[6] = {60, 20, 20, 60, 60, 20};
  static const float expected_u[6] = {6, 6, 2, 2, 6, 2};
  static const float expected_v[6] = {7, 3, 3, 7, 7, 3};
  uint32_t type;
  uint32_t count;
  uint32_t index;

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_SPRITES, 1,
                                     input, 3u, output, 6u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 6u);
  for (index = 0u; index < 6u; index++) {
    assert(output[index].color == input[1].color);
    assert(output[index].x == expected_x[index]);
    assert(output[index].y == expected_y[index]);
    assert(output[index].z == input[1].z);
    assert(output[index].u == expected_u[index]);
    assert(output[index].v == expected_v[index]);
  }
  input[1].z = 70000.0f;
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_SPRITES, 1,
                                     input, 2u, output, 6u,
                                     &type, &count) == 0);
  assert(output[0].z == 65535.0f && output[5].z == 65535.0f);
  input[1].z = -1.0f;
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_SPRITES, 1,
                                     input, 2u, output, 6u,
                                     &type, &count) == 0);
  assert(output[0].z == 0.0f && output[5].z == 0.0f);
}

/* ---- Chunking: large PSP primitives (>96 input vertices/indices) ---- */

typedef struct Triangle {
  uint32_t a;
  uint32_t b;
  uint32_t c;
} Triangle;

static uint32_t vertex_value(const VitaMipsGeVertex *v)
{
  return (uint32_t)v->x;
}

/* Hand-written reference: how a triangle strip/fan of arbitrary length
   decomposes into discrete triangles. This is the textbook definition of
   the topology, independent of any chunking. */
static void reference_strip_triangles(const VitaMipsGeVertex *input,
                                      uint32_t count, Triangle *out)
{
  uint32_t i;
  for (i = 0u; i + 2u < count; i++) {
    out[i].a = vertex_value(&input[i]);
    out[i].b = vertex_value(&input[i + 1u]);
    out[i].c = vertex_value(&input[i + 2u]);
  }
}

static void reference_fan_triangles(const VitaMipsGeVertex *input,
                                    uint32_t count, Triangle *out)
{
  uint32_t i;
  for (i = 0u; i + 2u < count; i++) {
    out[i].a = vertex_value(&input[0]);
    out[i].b = vertex_value(&input[i + 1u]);
    out[i].c = vertex_value(&input[i + 2u]);
  }
}

/* Drives the production chunker exactly the way an ARM GE backend would:
   assemble each chunk's local vertex array (prepending the hub for fan
   continuations), run it through the unmodified vitamips_ge_primitive_lower()
   - so every chunk still obeys the real 96-input/576-output caps - and
   decompose the STRIP/FAN vertex list it returns into triangles the same
   way the reference does. Returns the number of triangles collected. */
static uint32_t collect_strip_like_triangles(uint32_t primitive_type,
                                             const VitaMipsGeVertex *input,
                                             uint32_t total_count,
                                             uint32_t max_chunk_vertices,
                                             Triangle *out,
                                             uint32_t out_capacity)
{
  VitaMipsGePrimitiveChunker chunker;
  VitaMipsGePrimitiveChunk chunk;
  uint32_t triangle_count = 0u;
  int rc;

  assert(vitamips_ge_primitive_chunk_begin(&chunker, primitive_type,
                                           total_count,
                                           max_chunk_vertices) == 0);
  while ((rc = vitamips_ge_primitive_chunk_next(&chunker, &chunk)) == 1) {
    VitaMipsGeVertex local[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
    VitaMipsGeVertex lowered[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
    uint32_t local_count = 0u;
    uint32_t local_triangles;
    uint32_t type;
    uint32_t count;
    uint32_t i;

    assert(chunk.source_count +
               (chunk.has_hub ? 1u : 0u) <= max_chunk_vertices);
    if (chunk.has_hub)
      local[local_count++] = input[chunk.hub_source_index];
    for (i = 0u; i < chunk.source_count; i++)
      local[local_count++] = input[chunk.source_start + i];
    assert(vitamips_ge_primitive_lower(primitive_type, 0, local, local_count,
                                       lowered, local_count, &type,
                                       &count) == 0);
    assert(type == primitive_type && count == local_count);
    local_triangles = local_count - 2u;
    for (i = 0u; i < local_triangles; i++) {
      assert(triangle_count < out_capacity);
      out[triangle_count].a = vertex_value(
          primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN ?
              &lowered[0] : &lowered[i]);
      out[triangle_count].b = vertex_value(&lowered[i + 1u]);
      out[triangle_count].c = vertex_value(&lowered[i + 2u]);
      triangle_count++;
    }
  }
  assert(rc == 0);
  return triangle_count;
}

static void assert_triangles_equal(const Triangle *actual,
                                   const Triangle *reference, uint32_t count)
{
  uint32_t i;
  for (i = 0u; i < count; i++) {
    assert(actual[i].a == reference[i].a);
    assert(actual[i].b == reference[i].b);
    assert(actual[i].c == reference[i].c);
  }
}

/* Above 96 input vertices, a triangle strip must chunk with a 2-vertex
   overlap. Confirm the chunked-and-reassembled triangle sequence is
   IDENTICAL (same triangles, same order == winding preserved, none missing
   or duplicated at the seams) to the textbook strip decomposition. */
static void test_chunk_triangle_strip(void)
{
  enum { N = 200 };
  VitaMipsGeVertex input[N];
  Triangle reference[N];
  Triangle actual[N];
  uint32_t reference_count = N - 2u;
  uint32_t actual_count;
  uint32_t i;

  for (i = 0u; i < N; i++)
    input[i] = vertex(i + 1u);
  reference_strip_triangles(input, N, reference);
  actual_count = collect_strip_like_triangles(
      VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP, input, N,
      VITAMIPS_GE_MAX_PRIMITIVE_VERTICES, actual, N);
  assert(actual_count == reference_count);
  assert_triangles_equal(actual, reference, reference_count);
}

/* Above 96 input vertices, a triangle fan must chunk while keeping the hub
   (source vertex 0) resident in every continuation chunk plus a 1-vertex
   overlap. Same identity/no-seam-defect proof as the strip case. */
static void test_chunk_triangle_fan(void)
{
  enum { N = 200 };
  VitaMipsGeVertex input[N];
  Triangle reference[N];
  Triangle actual[N];
  uint32_t reference_count = N - 2u;
  uint32_t actual_count;
  uint32_t i;

  for (i = 0u; i < N; i++)
    input[i] = vertex(i + 1u);
  reference_fan_triangles(input, N, reference);
  actual_count = collect_strip_like_triangles(
      VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN, input, N,
      VITAMIPS_GE_MAX_PRIMITIVE_VERTICES, actual, N);
  assert(actual_count == reference_count);
  assert_triangles_equal(actual, reference, reference_count);
}

/* A line strip's lowering is purely local to each 2-vertex segment (emit_line
   looks only at the pair given), so calling the unmodified, capped
   vitamips_ge_primitive_lower() on each consecutive pair is itself a valid
   unchunked reference - it is exactly what an infinite-capacity lowering
   would produce for that segment. */
static void test_chunk_line_strip(void)
{
  enum { N = 150 };
  VitaMipsGeVertex input[N];
  VitaMipsGeVertex reference[(N - 1) * 6];
  VitaMipsGeVertex actual[(N - 1) * 6];
  uint32_t actual_total = 0u;
  uint32_t seg;
  uint32_t i;
  VitaMipsGePrimitiveChunker chunker;
  VitaMipsGePrimitiveChunk chunk;
  uint32_t type;
  uint32_t count;
  int rc;

  for (i = 0u; i < N; i++)
    input[i] = vertex(i + 1u);
  for (seg = 0u; seg + 1u < N; seg++) {
    VitaMipsGeVertex pair[2];
    pair[0] = input[seg];
    pair[1] = input[seg + 1u];
    assert(vitamips_ge_primitive_lower(
               VITAMIPS_GE_PRIMITIVE_LINE_STRIP, 1, pair, 2u,
               &reference[seg * 6u], 6u, &type, &count) == 0);
    assert(count == 6u);
  }

  assert(vitamips_ge_primitive_chunk_begin(
             &chunker, VITAMIPS_GE_PRIMITIVE_LINE_STRIP, N,
             VITAMIPS_GE_MAX_PRIMITIVE_VERTICES) == 0);
  while ((rc = vitamips_ge_primitive_chunk_next(&chunker, &chunk)) == 1) {
    VitaMipsGeVertex local[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
    VitaMipsGeVertex lowered[VITAMIPS_GE_MAX_LOWERED_VERTICES];
    uint32_t local_count = 0u;
    uint32_t k;

    assert(!chunk.has_hub);
    assert(chunk.source_count <= VITAMIPS_GE_MAX_PRIMITIVE_VERTICES);
    for (k = 0u; k < chunk.source_count; k++)
      local[local_count++] = input[chunk.source_start + k];
    assert(vitamips_ge_primitive_lower(
               VITAMIPS_GE_PRIMITIVE_LINE_STRIP, 1, local, local_count,
               lowered, VITAMIPS_GE_MAX_LOWERED_VERTICES, &type,
               &count) == 0);
    assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES);
    for (k = 0u; k < count; k++)
      actual[actual_total++] = lowered[k];
  }
  assert(rc == 0);
  assert(actual_total == (uint32_t)((N - 1) * 6));
  for (i = 0u; i < actual_total; i++) {
    assert(actual[i].color == reference[i].color);
    assert(actual[i].x == reference[i].x);
    assert(actual[i].y == reference[i].y);
    assert(actual[i].z == reference[i].z);
    assert(actual[i].u == reference[i].u);
    assert(actual[i].v == reference[i].v);
  }
}

/* Independent-primitive topologies (triangles here) chunk on primitive-unit
   boundaries with no overlap: every chunk must hold a whole multiple of the
   unit size so a triangle is never split across chunks. */
static void test_chunk_independent_triangles(void)
{
  enum { N = 300 }; /* 100 triangles; 96 is a multiple of 3 */
  VitaMipsGeVertex input[N];
  VitaMipsGeVertex actual[N];
  uint32_t actual_total = 0u;
  VitaMipsGePrimitiveChunker chunker;
  VitaMipsGePrimitiveChunk chunk;
  uint32_t type;
  uint32_t count;
  uint32_t i;
  int rc;

  for (i = 0u; i < N; i++)
    input[i] = vertex(i + 1u);
  assert(vitamips_ge_primitive_chunk_begin(
             &chunker, VITAMIPS_GE_PRIMITIVE_TRIANGLES, N,
             VITAMIPS_GE_MAX_PRIMITIVE_VERTICES) == 0);
  while ((rc = vitamips_ge_primitive_chunk_next(&chunker, &chunk)) == 1) {
    VitaMipsGeVertex local[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
    uint32_t local_count = 0u;
    uint32_t k;

    assert(!chunk.has_hub);
    assert(chunk.source_count % 3u == 0u);
    for (k = 0u; k < chunk.source_count; k++)
      local[local_count++] = input[chunk.source_start + k];
    assert(vitamips_ge_primitive_lower(
               VITAMIPS_GE_PRIMITIVE_TRIANGLES, 0, local, local_count,
               local, local_count, &type, &count) == 0);
    assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == local_count);
    for (k = 0u; k < count; k++)
      actual[actual_total++] = local[k];
  }
  assert(rc == 0);
  assert(actual_total == N);
  for (i = 0u; i < N; i++)
    expect_vertex(&actual[i], i + 1u);
}

/* Indexed continuity: chunk.source_start/source_count name positions in the
   INDEX stream, not raw vertex identity. Resolve through a small shuffled
   vertex pool - exactly how the ARM backend would read indices[source_start
   + k] and fetch that vertex from the (unwindowed) vertex buffer - and
   confirm the chunked path still reproduces the textbook fan decomposition
   of the fully-resolved vertex sequence. */
static void test_chunk_indexed_triangle_fan(void)
{
  enum { POOL = 50 };
  enum { N = 130 };
  VitaMipsGeVertex pool[POOL];
  uint32_t index_map[N];
  VitaMipsGeVertex resolved[N];
  Triangle reference[N];
  Triangle actual[N];
  uint32_t reference_count = N - 2u;
  uint32_t actual_count = 0u;
  VitaMipsGePrimitiveChunker chunker;
  VitaMipsGePrimitiveChunk chunk;
  uint32_t i;
  int rc;

  for (i = 0u; i < POOL; i++)
    pool[i] = vertex(i + 1u);
  for (i = 0u; i < N; i++)
    index_map[i] = (i * 7u + 3u) % POOL;
  for (i = 0u; i < N; i++)
    resolved[i] = pool[index_map[i]];
  reference_fan_triangles(resolved, N, reference);

  assert(vitamips_ge_primitive_chunk_begin(
             &chunker, VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN, N,
             VITAMIPS_GE_MAX_PRIMITIVE_VERTICES) == 0);
  while ((rc = vitamips_ge_primitive_chunk_next(&chunker, &chunk)) == 1) {
    VitaMipsGeVertex local[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
    VitaMipsGeVertex lowered[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
    uint32_t local_count = 0u;
    uint32_t local_triangles;
    uint32_t type;
    uint32_t count;
    uint32_t k;

    if (chunk.has_hub)
      local[local_count++] = pool[index_map[chunk.hub_source_index]];
    for (k = 0u; k < chunk.source_count; k++)
      local[local_count++] = pool[index_map[chunk.source_start + k]];
    assert(vitamips_ge_primitive_lower(
               VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN, 0, local, local_count,
               lowered, local_count, &type, &count) == 0);
    assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN &&
          count == local_count);
    local_triangles = local_count - 2u;
    for (k = 0u; k < local_triangles; k++) {
      actual[actual_count].a = vertex_value(&lowered[0]);
      actual[actual_count].b = vertex_value(&lowered[k + 1u]);
      actual[actual_count].c = vertex_value(&lowered[k + 2u]);
      actual_count++;
    }
  }
  assert(rc == 0);
  assert(actual_count == reference_count);
  assert_triangles_equal(actual, reference, reference_count);
}

static void test_chunk_boundaries(void)
{
  VitaMipsGePrimitiveChunker chunker;
  VitaMipsGePrimitiveChunk chunk;

  /* A primitive no larger than the chunk cap yields exactly one chunk with
     no hub splice. */
  assert(vitamips_ge_primitive_chunk_begin(
             &chunker, VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN, 10u, 96u) == 0);
  assert(vitamips_ge_primitive_chunk_next(&chunker, &chunk) == 1);
  assert(chunk.source_start == 0u && chunk.source_count == 10u &&
        !chunk.has_hub);
  assert(vitamips_ge_primitive_chunk_next(&chunker, &chunk) == 0);

  /* A cap too small to fit hub + overlap + a new vertex cannot progress. */
  assert(vitamips_ge_primitive_chunk_begin(
             &chunker, VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN, 10u, 2u) < 0);
  /* An independent topology needs at least one whole unit per chunk. */
  assert(vitamips_ge_primitive_chunk_begin(
             &chunker, VITAMIPS_GE_PRIMITIVE_TRIANGLES, 10u, 0u) < 0);
  assert(vitamips_ge_primitive_chunk_begin(
             &chunker, 7u, 10u, 96u) < 0);
}

static void test_rejections(void)
{
  VitaMipsGeVertex input[3] = {
    vertex(1u), vertex(2u), vertex(3u)
  };
  VitaMipsGeVertex output[6];
  uint32_t type;
  uint32_t count;

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_SPRITES, 0,
                                     input, 2u, output, 6u,
                                     &type, &count) < 0);
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_POINTS, 0,
                                     input, 1u, output, 6u,
                                     &type, &count) < 0);
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_LINE_STRIP, 1,
                                     input, 3u, output, 6u,
                                     &type, &count) < 0);
  assert(vitamips_ge_primitive_lower(7u, 1, input, 3u, output, 6u,
                                     &type, &count) < 0);
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_TRIANGLES, 1,
                                     input, 2u, output, 6u,
                                     &type, &count) < 0);
}

static void test_antialias_line(void)
{
  VitaMipsGeVertex a;
  VitaMipsGeVertex b;
  VitaMipsGeVertex out[16];
  uint32_t count;
  memset(&a, 0, sizeof(a));
  memset(&b, 0, sizeof(b));
  a.color = 0xff000000u;
  b.color = 0xff0000ffu;
  a.w = 1.0f;
  b.w = 1.0f;
  a.x = 10.0f;
  b.x = 14.0f;
  /* Through the pixel centres, half a pixel off them, and a quarter. */
  a.y = b.y = 20.5f;
  count = vitamips_ge_antialias_line(&a, &b, out, 16u);
  assert(count == 4u);
  assert(out[0].x == 10.0f && out[3].x == 13.0f && out[0].y == 20.0f);
  assert((out[0].color >> 24) == 128u);
  assert((out[0].color & 0xffu) < (out[3].color & 0xffu));
  a.y = b.y = 20.0f;
  count = vitamips_ge_antialias_line(&a, &b, out, 16u);
  assert(count == 4u && (out[1].color >> 24) == 0u);
  a.y = b.y = 20.25f;
  count = vitamips_ge_antialias_line(&a, &b, out, 16u);
  assert(count == 4u && (out[1].color >> 24) == 64u);
  /* Walks either way, and a diagonal counts as y-major. */
  a.y = b.y = 20.5f;
  count = vitamips_ge_antialias_line(&b, &a, out, 16u);
  assert(count == 4u && out[0].x == 14.0f && out[3].x == 11.0f);
  a.x = 10.5f;
  a.y = 10.5f;
  b.x = 13.5f;
  b.y = 13.5f;
  count = vitamips_ge_antialias_line(&a, &b, out, 16u);
  assert(count == 3u && out[2].x == 12.0f && out[2].y == 12.0f);
  assert((out[1].color >> 24) == 128u);
  /* w runs as 1/w: at t 0.4375 from 1 to 4 that is about 1.49, not 2.31. */
  a.x = 10.0f;
  b.x = 18.0f;
  a.y = b.y = 20.5f;
  b.w = 4.0f;
  count = vitamips_ge_antialias_line(&a, &b, out, 16u);
  assert(count == 8u && out[3].w > 1.4f && out[3].w < 1.6f);
  b.w = 1.0f;
  /* Capacity bounds it, and a point of a line draws nothing. */
  assert(vitamips_ge_antialias_line(&a, &b, out, 1u) == 1u);
  assert(vitamips_ge_antialias_line(&a, &a, out, 16u) == 0u);
}

/* An overlapping transfer shifted right by four bytes, from the model PPSSPP
   fitted on a PSP: the first group copies forward, and the second reads the slots
   it left behind. */
static void test_transfer_overlap_row(void)
{
  static uint8_t bytes[256] __attribute__((aligned(16)));
  uint32_t i;
  for (i = 0u; i < 256u; i++)
    bytes[i] = (uint8_t)i;
  vitamips_ge_transfer_overlap_row(bytes + 36, bytes + 32, 96u);
  assert(bytes[35] == 35u && bytes[36] == 32u && bytes[99] == 95u);
  assert(bytes[100] == 92u && bytes[103] == 95u);
  assert(bytes[104] == 32u && bytes[115] == 43u);
  assert(bytes[116] == 112u && bytes[131] == 127u && bytes[132] == 132u);
}

int main(void)
{
  test_antialias_line();
  test_transfer_overlap_row();
  {
    VitaMipsGeVertex in[4];
    VitaMipsGeVertex out[6];
    uint32_t type = 0u;
    uint32_t count = 0u;
    uint32_t index;
    for (index = 0u; index < 4u; index++) {
      memset(&in[index], 0, sizeof(in[index]));
      in[index].color = index + 1u;
      in[index].x = (float)index;
      in[index].nz = (float)index;
    }
    assert(vitamips_ge_primitive_flatten(VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP,
                                         in, 4u, out, 6u, &type, &count) == 0);
    assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 6u);
    assert(out[0].color == 3u && out[2].color == 3u && out[2].nz == 2.0f);
    /* The odd triangle swaps its first two vertices to keep its facing. */
    assert(out[3].x == 2.0f && out[4].x == 1.0f && out[5].x == 3.0f);
    assert(out[3].color == 4u);
    assert(vitamips_ge_primitive_flatten(VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN,
                                         in, 4u, out, 6u, &type, &count) == 0);
    assert(out[3].x == 0.0f && out[4].x == 2.0f && out[5].x == 3.0f);
    assert(out[3].color == 4u && out[0].color == 3u);
    assert(vitamips_ge_primitive_flatten(VITAMIPS_GE_PRIMITIVE_LINE_STRIP,
                                         in, 3u, out, 6u, &type, &count) == 0);
    assert(type == VITAMIPS_GE_PRIMITIVE_LINES && count == 4u);
    assert(out[0].x == 0.0f && out[0].color == 2u && out[1].x == 1.0f);
    assert(out[2].x == 1.0f && out[2].color == 3u);
    assert(vitamips_ge_primitive_flatten(VITAMIPS_GE_PRIMITIVE_SPRITES,
                                         in, 2u, out, 6u, &type, &count) == 0);
    assert(count == 0u);
    assert(vitamips_ge_primitive_flatten(VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP,
                                         in, 4u, out, 3u, &type, &count) < 0);
  }

  test_native_topologies();
  test_line_strip();
  test_clipped_line_strip_capacity();
  test_sprite_uses_second_vertex_attributes();
  test_rejections();
  test_chunk_triangle_strip();
  test_chunk_triangle_fan();
  test_chunk_line_strip();
  test_chunk_independent_triangles();
  test_chunk_indexed_triangle_fan();
  test_chunk_boundaries();
  puts("ge primitive tests: PASS");
  return 0;
}
