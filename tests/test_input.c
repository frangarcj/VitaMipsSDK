#include <stdint.h>
#include <stdio.h>

#include <vitamips/arm/services/input.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsShared shared = {0};
  VitaMipsInputData data;
  uint32_t sequence;

  /* Vita L1/R1 are 0x400/0x800; PSP software sees L/R as 0x100/0x200. */
  CHECK(vitamips_arm_input_map_buttons(0x000c00u) == 0x000300u);
  CHECK(vitamips_arm_input_map_buttons(0x00f0fbu) == 0x00f0fbu);
  CHECK(vitamips_arm_input_map_buttons(0x40000000u) == 0);

  vitamips_arm_input_publish(&shared, 0x123456789ull, 0x004408u,
                             1, 2, 3, 4);
  sequence = vitamips_input_read(&shared.input, &data);
  CHECK(sequence == 2);
  CHECK(data.timestamp == 0x23456789u);
  CHECK(data.buttons == 0x004108u);
  CHECK(data.lx == 1 && data.ly == 2 && data.rx == 3 && data.ry == 4);
  vitamips_arm_input_publish(&shared, 10, 0, 128, 127, 126, 125);
  CHECK(vitamips_input_read(&shared.input, &data) == 4);
  CHECK(data.timestamp == 10 && data.buttons == 0);
  CHECK(data.lx == 128 && data.ly == 127 && data.rx == 126 && data.ry == 125);
  CHECK(sizeof(VitaMipsShared) <= 0x100);
  puts("ok: atomic ARM-to-MIPS input snapshot and PSP button mapping");
  return 0;
}
