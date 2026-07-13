#include <vitamips/arm/services/log.h>

size_t vitamips_arm_log_drain(volatile VitaMipsShared *shared,
                              VitaMipsArmLogSink sink, void *context)
{
  char buffer[VITAMIPS_LOG_CAPACITY];
  size_t size;
  if (!shared || shared->magic != VITAMIPS_RPC_MAGIC || !sink)
    return 0;
  size = vitamips_log_read(&shared->log, buffer, sizeof(buffer));
  if (size)
    sink(context, buffer, size);
  return size;
}
