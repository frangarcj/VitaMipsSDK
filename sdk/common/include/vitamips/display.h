#ifndef VITAMIPS_DISPLAY_H
#define VITAMIPS_DISPLAY_H

#include <stdint.h>

#define VITAMIPS_DISPLAY_WIDTH 480u
#define VITAMIPS_DISPLAY_HEIGHT 272u
#define VITAMIPS_DISPLAY_STRIDE 512u
#define VITAMIPS_DISPLAY_STATE_ADDR 0xA8101000u
#define VITAMIPS_DEBUG_FB_ADDR 0xA8200000u

typedef struct VitaMipsDisplayState {
  volatile uint32_t sequence;
  volatile uint32_t framebuffer;
  volatile uint32_t mode;
  volatile uint32_t width;
  volatile uint32_t height;
  volatile uint32_t buffer_width;
  volatile uint32_t pixel_format;
  volatile uint32_t sync;
  volatile uint32_t vblank_count;
} VitaMipsDisplayState;

typedef struct VitaMipsDisplayConfig {
  uint32_t framebuffer;
  uint32_t mode;
  uint32_t width;
  uint32_t height;
  uint32_t buffer_width;
  uint32_t pixel_format;
  uint32_t sync;
} VitaMipsDisplayConfig;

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
  vitamips_display_barrier();
  state->sequence = sequence + 2u;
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
    vitamips_display_barrier();
    after = state->sequence;
  } while (before != after || (after & 1u));
  return before != 0;
}

#endif
