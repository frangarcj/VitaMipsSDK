#ifndef VITAMIPS_OFFSCREEN_GXM_H
#define VITAMIPS_OFFSCREEN_GXM_H

#include <stdint.h>

int offscreen_gxm_init(void);
int offscreen_gxm_draw(uint32_t rgba, uint32_t *hash_out);
const char *offscreen_gxm_last_stage(void);
void offscreen_gxm_fini(void);

#endif
