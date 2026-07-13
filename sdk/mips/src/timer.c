#include <vitamips/mips/timer.h>

int vitamips_timer_snapshot(uint32_t timer, VitaMipsTimerSnapshot *snapshot)
{
  volatile uint32_t *registers;
  if (timer >= VITAMIPS_TIMER_COUNT || !snapshot)
    return -1;
  registers = (volatile uint32_t *)vitamips_timer_register_base(timer);
  snapshot->control = registers[0];
  snapshot->base_count = registers[1];
  snapshot->prescale_numerator = registers[2];
  snapshot->prescale_denominator = registers[3];
  snapshot->current = *(volatile uint32_t *)(
      vitamips_timer_register_base(timer) + VITAMIPS_TIMER_CURRENT_OFFSET);
  return 0;
}
