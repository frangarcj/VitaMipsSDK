#ifndef VITAMIPS_MIPS_DISPLAY_H
#define VITAMIPS_MIPS_DISPLAY_H

#ifdef __cplusplus
extern "C" {
#endif

/* VitaMips extension. sceDisplay remains the PSP-compatible 480x272 API.
   This entry point additionally accepts exactly 960x544, avoiding the ARM
   presenter's 2x software scaling pass. */
int vitamipsDisplaySetFrameBuf(void *topaddr, unsigned int width,
                               unsigned int height, int bufferwidth,
                               int pixelformat, int sync);

#define VITAMIPS_HAS_VITA_NATIVE_DISPLAY 1

#ifdef __cplusplus
}
#endif

#endif
