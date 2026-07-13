#ifndef VITAMIPS_MIPS_TIMER_H
#define VITAMIPS_MIPS_TIMER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VITAMIPS_TIMER_COUNT 4u
#define VITAMIPS_TIMER_BASE 0xBC500000u
#define VITAMIPS_TIMER_STRIDE 0x10u
#define VITAMIPS_TIMER_CURRENT_OFFSET 0x100u
#define VITAMIPS_TIMER_COUNTER_MASK 0x003fffffu

typedef struct VitaMipsTimerSnapshot {
  uint32_t control;
  uint32_t base_count;
  uint32_t prescale_numerator;
  uint32_t prescale_denominator;
  uint32_t current;
} VitaMipsTimerSnapshot;

static inline uintptr_t vitamips_timer_register_base(uint32_t timer)
{
  return (uintptr_t)VITAMIPS_TIMER_BASE + timer * VITAMIPS_TIMER_STRIDE;
}

int vitamips_timer_snapshot(uint32_t timer, VitaMipsTimerSnapshot *snapshot);

#ifdef __cplusplus
}
#endif

#endif
