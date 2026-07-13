#ifndef VITAMIPS_ARM_SERVICES_CLOCK_H
#define VITAMIPS_ARM_SERVICES_CLOCK_H

#include <stdint.h>
#include <vitamips/rpc.h>

void vitamips_arm_clock_publish(volatile VitaMipsShared *shared,
                                uint64_t monotonic_us,
                                uint64_t realtime_us);
void vitamips_arm_clock_publish_monotonic(volatile VitaMipsShared *shared,
                                          uint64_t monotonic_us);
void vitamips_arm_clock_publish_realtime(volatile VitaMipsShared *shared,
                                         uint64_t realtime_us);

#endif
