#ifndef VITAMIPS_DISPLAY_H
#define VITAMIPS_DISPLAY_H

#include <stdint.h>

#define VITAMIPS_DISPLAY_WIDTH 480u
#define VITAMIPS_DISPLAY_HEIGHT 272u
#define VITAMIPS_DISPLAY_STRIDE 512u
#define VITAMIPS_VITA_WIDTH 960u
#define VITAMIPS_VITA_HEIGHT 544u
#define VITAMIPS_VITA_STRIDE 960u
#define VITAMIPS_DISPLAY_HCOUNT 286u
#define VITAMIPS_DISPLAY_VBLANK_LINES 14u
#define VITAMIPS_DISPLAY_FRAME_US 16683u
/* The page below the GE list arena: a guest's GE-visible statics take everything
   from 0x080c0000 to the debug framebuffer, and their contents would overwrite this. */
#define VITAMIPS_DISPLAY_STATE_ADDR 0xA803F000u
#define VITAMIPS_DEBUG_FB_ADDR 0xA8200000u

/* Power-on / inherited-state latch. Real PSP display hardware has no "no
   framebuffer" state: the display controller scans out whatever the
   previous owner (XMB, or the loader that launched this process) last
   latched into sceDisplaySetFrameBuf, continuously, until someone calls it
   again. Firmware/XMB conventionally leaves VRAM base latched at 480x272,
   stride 512, 8888 - that is the configuration this SDK publishes before
   any MIPS-side sceDisplaySetFrameBuf call, so a host reading the shared
   state before the guest program runs never observes an undefined/empty
   config. (Probing a real PSP's exact post-XMB latch could refine this
   choice further; VRAM base / 512-stride / 8888 is the best-known default.)
   Note buffer_width must be a multiple of 64 on real hardware - 512 is the
   canonical stride and satisfies that constraint.
   The framebuffer is expressed in this SDK's PSP-visible address space:
   emulated eDRAM lives at VITAMIPS_GE_EDRAM_PSP_ADDR (0x08300000), not at
   the real PSP's 0x04000000 - both sceDisplaySetFrameBuf validation and the
   host's CDRAM mapping reject addresses below 0x08000000. */
#define VITAMIPS_DISPLAY_POWERON_FRAMEBUFFER 0x08300000u
#define VITAMIPS_DISPLAY_POWERON_PIXEL_FORMAT 3u /* PSP_DISPLAY_PIXEL_FORMAT_8888 */

typedef struct VitaMipsDisplayState {
  volatile uint32_t sequence;
  volatile uint32_t framebuffer;
  volatile uint32_t mode;
  volatile uint32_t width;
  volatile uint32_t height;
  volatile uint32_t buffer_width;
  volatile uint32_t pixel_format;
  volatile uint32_t sync;
  volatile uint32_t activate_vcount;
  volatile uint32_t vblank_sequence;
  volatile uint32_t vblank_count;
  volatile uint32_t vblank_time_lo;
  volatile uint32_t vblank_time_hi;
} VitaMipsDisplayState;

typedef struct VitaMipsDisplayConfig {
  uint32_t framebuffer;
  uint32_t mode;
  uint32_t width;
  uint32_t height;
  uint32_t buffer_width;
  uint32_t pixel_format;
  uint32_t sync;
  uint32_t activate_vcount;
} VitaMipsDisplayConfig;

typedef struct VitaMipsDisplayTiming {
  uint32_t count;
  uint64_t timestamp_us;
} VitaMipsDisplayTiming;

static inline volatile VitaMipsDisplayState *vitamips_display_state(void)
{
  return (volatile VitaMipsDisplayState *)(uintptr_t)
      VITAMIPS_DISPLAY_STATE_ADDR;
}

static inline void vitamips_display_barrier(void)
{
  __asm__ volatile("" ::: "memory");
}

static inline void
vitamips_display_publish(volatile VitaMipsDisplayState *state,
                         const VitaMipsDisplayConfig *config)
{
  uint32_t sequence = state->sequence;
  state->sequence = sequence + 1u;
  vitamips_display_barrier();
  state->framebuffer = config->framebuffer;
  state->mode = config->mode;
  state->width = config->width;
  state->height = config->height;
  state->buffer_width = config->buffer_width;
  state->pixel_format = config->pixel_format;
  state->sync = config->sync;
  state->activate_vcount = config->activate_vcount;
  vitamips_display_barrier();
  state->sequence = sequence + 2u;
}

static inline void
vitamips_display_config_power_on(VitaMipsDisplayConfig *config)
{
  config->framebuffer = VITAMIPS_DISPLAY_POWERON_FRAMEBUFFER;
  config->mode = 0;
  config->width = VITAMIPS_DISPLAY_WIDTH;
  config->height = VITAMIPS_DISPLAY_HEIGHT;
  config->buffer_width = VITAMIPS_DISPLAY_STRIDE;
  config->pixel_format = VITAMIPS_DISPLAY_POWERON_PIXEL_FORMAT;
  config->sync = 0;
  config->activate_vcount = 0;
}

static inline void
vitamips_display_state_power_on(volatile VitaMipsDisplayState *state)
{
  VitaMipsDisplayConfig config;
  vitamips_display_config_power_on(&config);
  vitamips_display_publish(state, &config);
}

static inline int
vitamips_display_read(const volatile VitaMipsDisplayState *state,
                      VitaMipsDisplayConfig *config)
{
  uint32_t before;
  uint32_t after;
  do {
    before = state->sequence;
    if (before & 1u)
      continue;
    vitamips_display_barrier();
    config->framebuffer = state->framebuffer;
    config->mode = state->mode;
    config->width = state->width;
    config->height = state->height;
    config->buffer_width = state->buffer_width;
    config->pixel_format = state->pixel_format;
    config->sync = state->sync;
    config->activate_vcount = state->activate_vcount;
    vitamips_display_barrier();
    after = state->sequence;
  } while (before != after || (after & 1u));
  return before != 0;
}

static inline void
vitamips_display_publish_vblank(volatile VitaMipsDisplayState *state,
                                uint32_t count, uint64_t timestamp_us)
{
  uint32_t sequence = state->vblank_sequence;
  state->vblank_sequence = sequence + 1u;
  vitamips_display_barrier();
  state->vblank_count = count;
  state->vblank_time_lo = (uint32_t)timestamp_us;
  state->vblank_time_hi = (uint32_t)(timestamp_us >> 32);
  vitamips_display_barrier();
  state->vblank_sequence = sequence + 2u;
}

static inline int
vitamips_display_read_vblank(const volatile VitaMipsDisplayState *state,
                             VitaMipsDisplayTiming *timing)
{
  uint32_t before;
  uint32_t after;
  uint32_t lo;
  uint32_t hi;
  do {
    before = state->vblank_sequence;
    if (before & 1u)
      continue;
    vitamips_display_barrier();
    timing->count = state->vblank_count;
    lo = state->vblank_time_lo;
    hi = state->vblank_time_hi;
    vitamips_display_barrier();
    after = state->vblank_sequence;
  } while (before != after || (after & 1u));
  timing->timestamp_us = ((uint64_t)hi << 32) | lo;
  return before != 0 && timing->count != 0;
}

#endif
