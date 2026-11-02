#ifndef VITAMIPS_GE_PRIMITIVE_H
#define VITAMIPS_GE_PRIMITIVE_H

#include <stdint.h>

#include <vitamips/ge.h>

#define VITAMIPS_GE_MAX_PRIMITIVE_VERTICES 96u
#define VITAMIPS_GE_MAX_PROJECTED_VERTICES \
  (VITAMIPS_GE_MAX_PRIMITIVE_VERTICES * 2u)
#define VITAMIPS_GE_MAX_LOWERED_VERTICES \
  (VITAMIPS_GE_MAX_PRIMITIVE_VERTICES * 6u)

enum VitaMipsGePrimitiveType {
  VITAMIPS_GE_PRIMITIVE_POINTS = 0,
  VITAMIPS_GE_PRIMITIVE_LINES = 1,
  VITAMIPS_GE_PRIMITIVE_LINE_STRIP = 2,
  VITAMIPS_GE_PRIMITIVE_TRIANGLES = 3,
  VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP = 4,
  VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN = 5,
  VITAMIPS_GE_PRIMITIVE_SPRITES = 6
};

/*
 * Convert PSP GE topology to the subset consumed by the Vita GXM backend.
 * Points, lines, line strips and sprites must already be in PSP through/2D
 * coordinates: the real GE expands them after projection, not in object
 * space. Triangle lists/strips/fans retain either 2D or 3D coordinates.
 */
/* GU_FLAT: give every primitive the colour and normal of its last vertex, by
   rewriting lines and triangles as independent primitives that keep their
   winding. Other types have no per-primitive colour and are left alone: returns
   0 and sets output_count to 0. */
/* One antialiased line as the points the GE fills, each with its coverage as
   alpha. Returns how many were written; the end pixel is not drawn. */
/* One row of a block transfer whose rectangles overlap, as the GE copies it. */
void vitamips_ge_transfer_overlap_row(uint8_t *destination, const uint8_t *source,
                                      uint32_t bytes);

uint32_t vitamips_ge_antialias_line(const VitaMipsGeVertex *start,
                                    const VitaMipsGeVertex *end,
                                    VitaMipsGeVertex *output,
                                    uint32_t output_capacity);

int vitamips_ge_primitive_flatten(
    uint32_t primitive_type, const VitaMipsGeVertex *input,
    uint32_t input_count, VitaMipsGeVertex *output, uint32_t output_capacity,
    uint32_t *output_type, uint32_t *output_count);

int vitamips_ge_primitive_lower(
    uint32_t primitive_type, int transformed_2d,
    const VitaMipsGeVertex *input, uint32_t input_count,
    VitaMipsGeVertex *output, uint32_t output_capacity,
    uint32_t *output_type, uint32_t *output_count);

/*
 * PSP primitives with more than VITAMIPS_GE_MAX_PRIMITIVE_VERTICES input
 * vertices cannot go through vitamips_ge_primitive_lower() in one call (it
 * rejects them outright); a caller must instead decode/draw them in bounded
 * chunks. This iterator carries the per-topology continuity rules so a
 * chunk-driving loop (in the ARM GE backend, which owns the raw vertex/index
 * memory) never has to re-derive them:
 *
 *   - independent topologies (points/lines/triangles/sprites) chunk on
 *     primitive-unit boundaries with no overlap.
 *   - line strips overlap 1 vertex between chunks.
 *   - triangle strips overlap 2 vertices between chunks (an even overlap
 *     keeps strip winding parity: the first local vertex of every
 *     continuation chunk lands on the same global parity as the strip's
 *     built-in per-vertex winding alternation).
 *   - triangle fans keep source vertex 0 (the hub) resident in every
 *     continuation chunk, plus 1 overlap vertex carried from the previous
 *     chunk's tail.
 *   - indexed primitives chunk the index window with the same rules; the
 *     vertex buffer itself is never re-windowed, only which indices are
 *     read from it.
 *
 * Each chunk names a contiguous [source_start, source_start + source_count)
 * range of the ORIGINAL PSP primitive's vertex/index stream; no vertex data
 * is duplicated, only re-referenced. A TRIANGLE_FAN continuation chunk
 * additionally requires source index hub_source_index (always 0) to be
 * decoded as this chunk's local vertex 0, ahead of the contiguous range.
 */
typedef struct VitaMipsGePrimitiveChunk {
  uint32_t source_start;
  uint32_t source_count;
  uint32_t hub_source_index;
  uint8_t has_hub;
  uint8_t reserved[3];
} VitaMipsGePrimitiveChunk;

typedef struct VitaMipsGePrimitiveChunker {
  uint32_t primitive_type;
  uint32_t total_count;
  uint32_t max_chunk_vertices;
  uint32_t next_start;
  uint32_t emitted;
  int done;
} VitaMipsGePrimitiveChunker;

/*
 * Start chunking one PSP primitive of total_count input vertices/indices,
 * each chunk bounded to at most max_chunk_vertices (VITAMIPS_GE_MAX_
 * PRIMITIVE_VERTICES in production; parameterized so tests can exercise the
 * continuity math with small numbers). Returns 0, or -1 if primitive_type is
 * not a recognized topology, total_count is 0, or max_chunk_vertices is too
 * small to make forward progress for this topology.
 */
int vitamips_ge_primitive_chunk_begin(VitaMipsGePrimitiveChunker *chunker,
                                      uint32_t primitive_type,
                                      uint32_t total_count,
                                      uint32_t max_chunk_vertices);

/*
 * Produce the next chunk. Returns 1 with *chunk filled in, 0 once every
 * source vertex/index has been covered, or -1 on an internal invariant
 * failure (a misconfigured max_chunk_vertices that chunk_begin should
 * already have rejected).
 */
int vitamips_ge_primitive_chunk_next(VitaMipsGePrimitiveChunker *chunker,
                                     VitaMipsGePrimitiveChunk *chunk);

#endif
