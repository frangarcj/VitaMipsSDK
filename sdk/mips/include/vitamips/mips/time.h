#ifndef VITAMIPS_MIPS_TIME_H
#define VITAMIPS_MIPS_TIME_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void vitamips_time_init(void);
uint64_t vitamips_time_monotonic_us(void);
uint64_t vitamips_time_realtime_us(void);

#ifdef __cplusplus
}
#endif

#endif
