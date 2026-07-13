#ifndef VITAMIPS_SCREEN_GXM_H
#define VITAMIPS_SCREEN_GXM_H

#include <stdint.h>

#include <vitamips/draw_rpc.h>

/* On-screen GXM renderer that presents through the SceCompat framebuffer path
   (sceCompatFrameBufferInit + sceCompatLCDCSync) instead of a private GXM
   display queue, so it cooperates with the compat display owner rather than
   racing it. See research notes on pspemu_eboot.elf 0x81005624 for the
   framebuffer recipe this mirrors. */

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

const char *screen_gxm_last_stage(void);

/* Return code of the last sceDisplaySetFrameBuf flip (0 == ok). */
int screen_gxm_display_result(void);

void screen_gxm_fini(void);

#endif
