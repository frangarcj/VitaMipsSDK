#include <vitamips/arm/services/clock.h>

void vitamips_arm_clock_publish(volatile VitaMipsShared *shared,
                                uint64_t monotonic_us,
                                uint64_t realtime_us)
{
  if (!shared)
    return;
  vitamips_arm_clock_publish_monotonic(shared, monotonic_us);
  vitamips_arm_clock_publish_realtime(shared, realtime_us);
}

void vitamips_arm_clock_publish_monotonic(volatile VitaMipsShared *shared,
                                          uint64_t monotonic_us)
{
  if (shared)
    vitamips_clock_publish(&shared->monotonic_clock, monotonic_us);
}

void vitamips_arm_clock_publish_realtime(volatile VitaMipsShared *shared,
                                         uint64_t realtime_us)
{
  if (shared)
    vitamips_clock_publish(&shared->realtime_clock, realtime_us);
}
