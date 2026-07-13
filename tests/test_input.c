#include <stdint.h>
#include <stdio.h>

#include <vitamips/arm/services/input.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsInputData data;
  VitaMipsInputData mailbox;
  volatile uint32_t commit;

  /* Vita L1/R1 are 0x400/0x800; PSP software sees L/R as 0x100/0x200. */
  CHECK(vitamips_arm_input_map_buttons(0x000c00u) == 0x000300u);
  CHECK(vitamips_arm_input_map_buttons(0x00f0fbu) == 0x00f0fbu);
  CHECK(vitamips_arm_input_map_buttons(0x40000000u) == 0);

  vitamips_arm_input_translate(&data, 0x123456789ull, 0x004408u,
                               1, 2, 3, 4);
  CHECK(data.timestamp == 0x23456789u);
  CHECK(data.buttons == 0x004108u);
  CHECK(data.lx == 1 && data.ly == 2 && data.rx == 3 && data.ry == 4);
  vitamips_arm_input_translate(&data, 10, 0, 128, 127, 126, 125);
  CHECK(data.timestamp == 10 && data.buttons == 0);
  CHECK(data.lx == 128 && data.ly == 127 && data.rx == 126 && data.ry == 125);
  CHECK(data.reserved[0] == 0 && data.reserved[1] == 0 &&
        data.reserved[2] == 0 && data.reserved[3] == 0);

  mailbox = data;
  commit = mailbox.timestamp;
  CHECK(vitamips_input_try_read_committed(&commit, &mailbox, &data));
  CHECK(data.timestamp == 10 && data.rx == 126);
  commit = 11;
  CHECK(!vitamips_input_try_read_committed(&commit, &mailbox, &data));
  CHECK(sizeof(VitaMipsInputData) == 0x10);
  puts("ok: SceCompat controller commit, layout and Vita-to-PSP mapping");
  return 0;
}
