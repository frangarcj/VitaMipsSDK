#include <errno.h>
#include <stdint.h>
#include <sys/time.h>
#include <sys/times.h>
#include <time.h>

#include <vitamips/clock.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/mips/time.h>

static uint64_t g_last_microseconds;

void vitamips_time_init(void)
{
  g_last_microseconds = 0;
}

uint64_t vitamips_time_monotonic_us(void)
{
  uint64_t current = vitamips_clock_read(
      &vitamips_mips_shared()->monotonic_clock);
  if (current < g_last_microseconds)
    return g_last_microseconds;
  g_last_microseconds = current;
  return current;
}

uint64_t vitamips_time_realtime_us(void)
{
  return vitamips_clock_read(&vitamips_mips_shared()->realtime_clock);
}

int _gettimeofday(struct timeval *time_value, void *timezone_value)
{
  uint64_t usec;
  (void)timezone_value;
  if (!time_value) {
    errno = EINVAL;
    return -1;
  }
  usec = vitamips_time_realtime_us();
  time_value->tv_sec = (time_t)(usec / 1000000ull);
  time_value->tv_usec = (suseconds_t)(usec % 1000000ull);
  return 0;
}

/* Newlib's clock() is _times() plus an addition, and the PSP toolchain sets
   CLOCKS_PER_SEC to 1000000 - so the process time this reports has to be
   microseconds. Bare metal has one runnable image and no kernel/user split:
   elapsed monotonic time is the whole of it. */
clock_t _times(struct tms *buffer)
{
  clock_t now = (clock_t)vitamips_time_monotonic_us();
  if (!buffer) {
    errno = EINVAL;
    return (clock_t)-1;
  }
  buffer->tms_utime = now;
  buffer->tms_stime = 0;
  buffer->tms_cutime = 0;
  buffer->tms_cstime = 0;
  return now;
}

int clock_gettime(clockid_t clock_id, struct timespec *time_value)
{
  uint64_t usec;
  if (!time_value || (clock_id != CLOCK_MONOTONIC &&
                      clock_id != CLOCK_REALTIME)) {
    errno = EINVAL;
    return -1;
  }
  usec = clock_id == CLOCK_MONOTONIC ? vitamips_time_monotonic_us() :
                                      vitamips_time_realtime_us();
  time_value->tv_sec = (time_t)(usec / 1000000ull);
  time_value->tv_nsec = (long)(usec % 1000000ull) * 1000l;
  return 0;
}
