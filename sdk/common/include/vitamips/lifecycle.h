#ifndef VITAMIPS_LIFECYCLE_H
#define VITAMIPS_LIFECYCLE_H

#include <stdint.h>

/* Power lifecycle shared between the ARM host and the bare-metal MIPS
   payload. When the Vita suspends, the whole host process - and with it the
   emulated Allegrex - is frozen by the kernel; on resume wall-clock time has
   jumped forward. This state machine hides that jump from the monotonic
   clock so MIPS timers do not all fire at once, and exposes a suspend epoch
   the payload can observe to react to a resume. */

enum VitaMipsLifecycleState {
  VITAMIPS_LIFECYCLE_RUNNING = 0,
  /* ARM asked the emulated core to stop issuing new work. */
  VITAMIPS_LIFECYCLE_QUIESCING = 1,
  /* No request is in flight; safe for the kernel to freeze the process. */
  VITAMIPS_LIFECYCLE_SUSPENDED = 2,
  /* Resumed; ARM is re-arming display and transport before running. */
  VITAMIPS_LIFECYCLE_RESUMING = 3
};

/* Placed inside the shared SRAM block. ARM is the only writer; MIPS reads
   state and epoch. epoch is the commit word: it is bumped last, after the
   accumulator, so a MIPS reader that sees a new epoch also sees the updated
   monotonic correction. */
typedef struct VitaMipsLifecycle {
  volatile uint32_t state;
  volatile uint32_t epoch;
  volatile uint32_t suspend_raw_lo;
  volatile uint32_t suspend_raw_hi;
  volatile uint32_t accumulator_lo;
  volatile uint32_t accumulator_hi;
  volatile uint32_t suspend_count;
  volatile uint32_t reserved;
} VitaMipsLifecycle;

static inline uint64_t vitamips_lifecycle_accumulator(
    const VitaMipsLifecycle *lifecycle)
{
  return ((uint64_t)lifecycle->accumulator_hi << 32) |
         lifecycle->accumulator_lo;
}

void vitamips_lifecycle_init(VitaMipsLifecycle *lifecycle);

/* RUNNING -> QUIESCING. Returns 0, or -1 if not currently running. */
int vitamips_lifecycle_begin_suspend(VitaMipsLifecycle *lifecycle,
                                     uint64_t raw_microseconds);

/* QUIESCING -> SUSPENDED once the caller confirmed no request is in flight. */
int vitamips_lifecycle_confirm_suspended(VitaMipsLifecycle *lifecycle);

/* SUSPENDED (or QUIESCING, if the freeze raced the confirm) -> RESUMING.
   Adds the elapsed suspended interval to the accumulator. A resume seen
   without a recorded suspend timestamp adds nothing rather than a bogus
   gap. */
int vitamips_lifecycle_begin_resume(VitaMipsLifecycle *lifecycle,
                                    uint64_t raw_microseconds);

/* RESUMING -> RUNNING, bumping the epoch as the final commit. */
int vitamips_lifecycle_complete_resume(VitaMipsLifecycle *lifecycle);

/* Monotonic microseconds: raw wall clock minus the total suspended time,
   clamped so it never runs backwards. Safe to call in any state. */
uint64_t vitamips_lifecycle_monotonic(const VitaMipsLifecycle *lifecycle,
                                      uint64_t raw_microseconds);

#endif
