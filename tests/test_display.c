#include <stdint.h>
#include <stdio.h>

#include <vitamips/display.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsDisplayState state = {0};
  VitaMipsDisplayConfig input = {
    VITAMIPS_DEBUG_FB_ADDR, 0, VITAMIPS_DISPLAY_WIDTH,
    VITAMIPS_DISPLAY_HEIGHT, VITAMIPS_DISPLAY_STRIDE, 3, 1, 42
  };
  VitaMipsDisplayConfig output = {0};
  VitaMipsDisplayTiming timing = {0};

  CHECK(!vitamips_display_read(&state, &output));
  vitamips_display_publish(&state, &input);
  CHECK(state.sequence == 2);
  CHECK(vitamips_display_read(&state, &output));
  CHECK(output.framebuffer == VITAMIPS_DEBUG_FB_ADDR);
  CHECK(output.width == 480 && output.height == 272);
  CHECK(output.buffer_width == 512 && output.pixel_format == 3);
  CHECK(output.activate_vcount == 42);
  CHECK(!vitamips_display_read_vblank(&state, &timing));
  vitamips_display_publish_vblank(&state, 1234, 0x1122334455667788ull);
  CHECK(state.vblank_sequence == 2);
  CHECK(vitamips_display_read_vblank(&state, &timing));
  CHECK(timing.count == 1234);
  CHECK(timing.timestamp_us == 0x1122334455667788ull);
  input.width = VITAMIPS_VITA_WIDTH;
  input.height = VITAMIPS_VITA_HEIGHT;
  input.buffer_width = VITAMIPS_VITA_STRIDE;
  vitamips_display_publish(&state, &input);
  CHECK(vitamips_display_read(&state, &output));
  CHECK(output.width == 960 && output.height == 544);
  puts("ok: PSP/native display config and atomic VBlank timing");
  return 0;
}
