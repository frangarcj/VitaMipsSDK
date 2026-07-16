#ifndef VITAMIPS_GE_TEXTURE_CODEC_H
#define VITAMIPS_GE_TEXTURE_CODEC_H

#include <stdint.h>

uint32_t vitamips_ge_texture_row_bytes(uint32_t pixels, uint32_t format);
uint32_t vitamips_ge_texture_rows(uint32_t height, uint32_t format);
uint32_t vitamips_ge_clut_index(uint32_t raw, uint32_t shift,
                               uint32_t mask, uint32_t start,
                               uint32_t clut_format);
int vitamips_ge_reorder_dxt(uint32_t format, const void *source,
                           uint32_t source_width, uint32_t width,
                           uint32_t height, void *destination,
                           uint32_t destination_size);

#endif
