#include <stdint.h>
#include <stdio.h>

#include <vitamips/clock.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsClockSnapshot clock = {0, 0, 0};
  uint64_t values[] = {
    0,
    1,
    0xffffffffull,
    0x100000000ull,
    0x123456789abcdef0ull,
    UINT64_MAX
  };
  unsigned i;
  for (i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
    uint32_t previous_sequence = clock.sequence;
    vitamips_clock_publish(&clock, values[i]);
    CHECK(clock.sequence == previous_sequence + 2u);
    CHECK((clock.sequence & 1u) == 0);
    CHECK(vitamips_clock_read(&clock) == values[i]);
  }
  puts("ok: ARM-to-MIPS monotonic clock snapshot");
  return 0;
}
