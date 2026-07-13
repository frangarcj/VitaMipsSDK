#ifndef VITAMIPS_CLOCK_H
#define VITAMIPS_CLOCK_H

#include <stdint.h>

typedef struct VitaMipsClockSnapshot {
  volatile uint32_t sequence;
  volatile uint32_t microseconds_lo;
  volatile uint32_t microseconds_hi;
} VitaMipsClockSnapshot;

static inline void vitamips_clock_barrier(void)
{
#if defined(__GNUC__) || defined(__clang__)
  __sync_synchronize();
#endif
}

/* ARM writer: odd sequence while updating, even sequence when stable. */
static inline void vitamips_clock_publish(volatile VitaMipsClockSnapshot *clock,
                                          uint64_t microseconds)
{
  uint32_t sequence = clock->sequence;
  clock->sequence = sequence + 1u;
  vitamips_clock_barrier();
  clock->microseconds_lo = (uint32_t)microseconds;
  clock->microseconds_hi = (uint32_t)(microseconds >> 32);
  vitamips_clock_barrier();
  clock->sequence = sequence + 2u;
}

/* MIPS reader: retry if a 64-bit value was torn across the two 32-bit cores. */
static inline uint64_t
vitamips_clock_read(const volatile VitaMipsClockSnapshot *clock)
{
  uint32_t before;
  uint32_t after;
  uint32_t lo;
  uint32_t hi;
  do {
    before = clock->sequence;
    if (before & 1u)
      continue;
    vitamips_clock_barrier();
    lo = clock->microseconds_lo;
    hi = clock->microseconds_hi;
    vitamips_clock_barrier();
    after = clock->sequence;
  } while (before != after || (after & 1u));
  return ((uint64_t)hi << 32) | lo;
}

#endif
