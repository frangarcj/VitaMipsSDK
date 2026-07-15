#ifndef VITAMIPS_SCREEN_GXM_H
#define VITAMIPS_SCREEN_GXM_H

#include <stdint.h>

#include <vitamips/draw_rpc.h>
#include <vitamips/ge.h>

/* On-screen GXM renderer with a static Vita framebuffer and no private GXM
   display queue. The PSP debug path currently presents with SceDisplay; the
   separate sceCompatFrameBufferInit/LCDCSync contract remains under reverse
   and must not be implied by this backend. */

int screen_gxm_init(void);

/* Render a solid background plus a centered triangle tinted by rgba, then
   present the framebuffer. */
int screen_gxm_present(uint32_t rgba);

/* Render a MIPS-supplied draw list: a solid background plus the triangles whose
   positions the MIPS serialized, tinted by `flat_color`, then present. This is
   what proves the on-screen geometry is driven by the MIPS over the Kermit RPC,
   not by the launcher. `coords` holds 2*vcount int32 clip-space coordinates in
   1/1024 fixed point (x,y interleaved); the MIPS uses integers (no FPU) and we
   convert here. `vcount` is a multiple of 3 (triangles). */
int screen_gxm_draw_list(const int32_t *coords, uint32_t vcount,
                         uint32_t flat_color);

/* Compile the first GE fixed-function shader key through vitaShaRK/SceShaccCg
   and register it with the existing GXM patcher. */
int screen_gxm_ge_init(void);

/* Render the currently supported PSP GE primitive: unindexed triangles using
   RGBA8888 + float xyz + GU_TRANSFORM_2D. */
int screen_gxm_draw_ge(const VitaMipsGeVertexBasic2D *vertices,
                       uint32_t vertex_count, uint32_t vertex_type,
                       uint32_t primitive_type,
                       const VitaMipsGeRasterState *raster);

/* Execute PSPSDK's CMODE + sprite clear envelope. */
int screen_gxm_clear_ge(const VitaMipsGeVertexClear2D *vertices,
                        uint32_t vertex_count,
                        const VitaMipsGeRasterState *raster);

int screen_gxm_blit_psp(const void *pixels, uint32_t stride,
                        uint32_t pixel_format);

/* Present either the PSP 480x272 surface (integer 2x scale) or a native Vita
   960x544 surface (1:1 copy). */
int screen_gxm_blit_linear(const void *pixels, uint32_t width,
                           uint32_t height, uint32_t stride,
                           uint32_t pixel_format);

const char *screen_gxm_last_stage(void);

/* Return code of the last sceDisplaySetFrameBuf flip (0 == ok). */
int screen_gxm_display_result(void);

void screen_gxm_fini(void);

#endif
