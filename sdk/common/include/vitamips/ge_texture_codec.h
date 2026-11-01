#ifndef VITAMIPS_GE_TEXTURE_CODEC_H
#define VITAMIPS_GE_TEXTURE_CODEC_H

#include <stdint.h>

#include <vitamips/ge.h>

uint32_t vitamips_ge_texture_row_bytes(uint32_t pixels, uint32_t format);
uint32_t vitamips_ge_texture_rows(uint32_t height, uint32_t format);
uint32_t vitamips_ge_clut_index(uint32_t raw, uint32_t shift,
                               uint32_t mask, uint32_t start,
                               uint32_t clut_format);
int vitamips_ge_reorder_dxt(uint32_t format, const void *source,
                           uint32_t source_width, uint32_t width,
                           uint32_t height, void *destination,
                           uint32_t destination_size);
int vitamips_ge_unswizzle_texture(const void *source, uint32_t source_stride,
                                  uint32_t height, void *destination,
                                  uint32_t destination_stride,
                                  uint32_t copied_bytes);
int vitamips_ge_linear_mip_layout(const VitaMipsGeTextureState *state,
                                  uint32_t offsets[8], uint32_t strides[8],
                                  uint32_t *total_size);
/* Decode any PSP format, swizzled or not, to RGBA8888. */
int vitamips_ge_decode_level_rgba(const VitaMipsGeTextureState *state,
                                  uint32_t level, const void *source,
                                  const void *clut, void *destination,
                                  uint32_t destination_stride);
uint64_t vitamips_ge_texture_content_hash(const void *data, uint32_t size);
uint64_t vitamips_ge_texture_content_hash_seed(uint64_t seed,
                                               const void *data,
                                               uint32_t size);
int vitamips_ge_texture_descriptor_matches(
    const VitaMipsGeTextureState *cached,
    const VitaMipsGeTextureState *candidate);
int vitamips_ge_texture_descriptor_matches_ignoring_flush(
    const VitaMipsGeTextureState *cached,
    const VitaMipsGeTextureState *candidate);

#endif
