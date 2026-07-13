#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/runtime.h>
#include <vitamips/mips/timer.h>

static void wait_log_drain(volatile VitaMipsShared *shared)
{
  uint32_t spins;
  for (spins = 0; spins < 10000000u &&
                  shared->log.tail != shared->log.head; spins++)
    __asm__ volatile ("nop");
}

int main(int argc, char **argv)
{
  volatile VitaMipsShared *shared;
  VitaMipsTimerSnapshot before[VITAMIPS_TIMER_COUNT];
  VitaMipsTimerSnapshot after[VITAMIPS_TIMER_COUNT];
  uint32_t timer;
  volatile uint32_t delay;

  (void)argc;
  (void)argv;
  shared = vitamips_mips_shared();
  while (!shared->arm_ready) { }
  printf("VitaMips timer probe (read-only)\n");
  wait_log_drain(shared);

  for (timer = 0; timer < VITAMIPS_TIMER_COUNT; timer++)
    vitamips_timer_snapshot(timer, &before[timer]);
  for (delay = 0; delay < 500000u; delay++)
    __asm__ volatile ("nop");
  for (timer = 0; timer < VITAMIPS_TIMER_COUNT; timer++) {
    uint32_t a;
    uint32_t b;
    vitamips_timer_snapshot(timer, &after[timer]);
    a = before[timer].current & VITAMIPS_TIMER_COUNTER_MASK;
    b = after[timer].current & VITAMIPS_TIMER_COUNTER_MASK;
    printf("T%u ctl=%08x base=%08x n=%08x d=%08x\n",
           (unsigned int)timer, (unsigned int)before[timer].control,
           (unsigned int)before[timer].base_count,
           (unsigned int)before[timer].prescale_numerator,
           (unsigned int)before[timer].prescale_denominator);
    wait_log_drain(shared);
    printf("T%u now=%06x->%06x %s\n", (unsigned int)timer,
           (unsigned int)a, (unsigned int)b,
           a == b ? "STATIC" : "RUNNING");
    wait_log_drain(shared);
  }
  printf("probe complete; no timer register was written\n");
  wait_log_drain(shared);
  return 0;
}
