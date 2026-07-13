#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/timer.h>

int main(void)
{
  uint32_t timer;
  for (timer = 0; timer < VITAMIPS_TIMER_COUNT; timer++) {
    uintptr_t base = vitamips_timer_register_base(timer);
    assert(base == 0xBC500000u + timer * 0x10u);
    assert(base + VITAMIPS_TIMER_CURRENT_OFFSET ==
           0xBC500100u + timer * 0x10u);
  }
  puts("ok: Allegrex system timer register map");
  return 0;
}
