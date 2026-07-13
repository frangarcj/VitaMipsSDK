#ifndef VITAMIPS_ARM_SERVICES_LOG_H
#define VITAMIPS_ARM_SERVICES_LOG_H

#include <stddef.h>
#include <vitamips/rpc.h>

typedef void (*VitaMipsArmLogSink)(void *context, const char *data,
                                  size_t size);

size_t vitamips_arm_log_drain(volatile VitaMipsShared *shared,
                              VitaMipsArmLogSink sink, void *context);

#endif
