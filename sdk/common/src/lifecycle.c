#include <vitamips/lifecycle.h>

static uint64_t suspend_raw(const VitaMipsLifecycle *lifecycle)
{
  return ((uint64_t)lifecycle->suspend_raw_hi << 32) |
         lifecycle->suspend_raw_lo;
}

static void store_accumulator(VitaMipsLifecycle *lifecycle, uint64_t value)
{
  lifecycle->accumulator_lo = (uint32_t)value;
  lifecycle->accumulator_hi = (uint32_t)(value >> 32);
}

void vitamips_lifecycle_init(VitaMipsLifecycle *lifecycle)
{
  if (!lifecycle)
    return;
  lifecycle->state = VITAMIPS_LIFECYCLE_RUNNING;
  lifecycle->epoch = 0;
  lifecycle->suspend_raw_lo = 0;
  lifecycle->suspend_raw_hi = 0;
  lifecycle->accumulator_lo = 0;
  lifecycle->accumulator_hi = 0;
  lifecycle->suspend_count = 0;
  lifecycle->reserved = 0;
}

int vitamips_lifecycle_begin_suspend(VitaMipsLifecycle *lifecycle,
                                     uint64_t raw_microseconds)
{
  if (!lifecycle || lifecycle->state != VITAMIPS_LIFECYCLE_RUNNING)
    return -1;
  lifecycle->suspend_raw_lo = (uint32_t)raw_microseconds;
  lifecycle->suspend_raw_hi = (uint32_t)(raw_microseconds >> 32);
  lifecycle->state = VITAMIPS_LIFECYCLE_QUIESCING;
  return 0;
}

int vitamips_lifecycle_confirm_suspended(VitaMipsLifecycle *lifecycle)
{
  if (!lifecycle || lifecycle->state != VITAMIPS_LIFECYCLE_QUIESCING)
    return -1;
  lifecycle->state = VITAMIPS_LIFECYCLE_SUSPENDED;
  return 0;
}

int vitamips_lifecycle_begin_resume(VitaMipsLifecycle *lifecycle,
                                    uint64_t raw_microseconds)
{
  uint64_t start;
  if (!lifecycle ||
      (lifecycle->state != VITAMIPS_LIFECYCLE_SUSPENDED &&
       lifecycle->state != VITAMIPS_LIFECYCLE_QUIESCING))
    return -1;
  start = suspend_raw(lifecycle);
  /* Only credit a forward gap; a clock that did not advance (or ran
     backwards across an RTC edit) must not shrink the accumulator. */
  if (raw_microseconds > start)
    store_accumulator(lifecycle,
                      vitamips_lifecycle_accumulator(lifecycle) +
                          (raw_microseconds - start));
  lifecycle->state = VITAMIPS_LIFECYCLE_RESUMING;
  return 0;
}

int vitamips_lifecycle_complete_resume(VitaMipsLifecycle *lifecycle)
{
  if (!lifecycle || lifecycle->state != VITAMIPS_LIFECYCLE_RESUMING)
    return -1;
  lifecycle->suspend_count++;
  /* epoch is the commit word: bumped last so a reader that observes it also
     observes the updated accumulator. */
  lifecycle->epoch++;
  lifecycle->state = VITAMIPS_LIFECYCLE_RUNNING;
  return 0;
}

uint64_t vitamips_lifecycle_monotonic(const VitaMipsLifecycle *lifecycle,
                                      uint64_t raw_microseconds)
{
  uint64_t accumulator;
  if (!lifecycle)
    return raw_microseconds;
  accumulator = vitamips_lifecycle_accumulator(lifecycle);
  /* QUIESCING and SUSPENDED: the accumulator does not yet include the
     current gap, so freeze monotonic time at the suspend instant instead of
     letting the still-advancing raw clock leak through. begin_resume folds
     the gap into the accumulator, after which RESUMING and RUNNING simply
     continue as raw minus accumulator - which lands exactly on the frozen
     value and moves forward from there. */
  if (lifecycle->state == VITAMIPS_LIFECYCLE_QUIESCING ||
      lifecycle->state == VITAMIPS_LIFECYCLE_SUSPENDED) {
    uint64_t frozen = suspend_raw(lifecycle);
    uint64_t frozen_monotonic =
        frozen > accumulator ? frozen - accumulator : 0u;
    uint64_t live_monotonic =
        raw_microseconds > accumulator ? raw_microseconds - accumulator : 0u;
    return live_monotonic < frozen_monotonic ? live_monotonic
                                             : frozen_monotonic;
  }
  return raw_microseconds > accumulator ? raw_microseconds - accumulator : 0u;
}
