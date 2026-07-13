#include <stdint.h>
#include <stdio.h>

#include <vitamips/display.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsDisplayState state = {0};
  VitaMipsDisplayConfig input = {
    VITAMIPS_DEBUG_FB_ADDR, 0, VITAMIPS_DISPLAY_WIDTH,
    VITAMIPS_DISPLAY_HEIGHT, VITAMIPS_DISPLAY_STRIDE, 3, 1
  };
  VitaMipsDisplayConfig output = {0};

  CHECK(!vitamips_display_read(&state, &output));
  vitamips_display_publish(&state, &input);
  CHECK(state.sequence == 2);
  CHECK(vitamips_display_read(&state, &output));
  CHECK(output.framebuffer == VITAMIPS_DEBUG_FB_ADDR);
  CHECK(output.width == 480 && output.height == 272);
  CHECK(output.buffer_width == 512 && output.pixel_format == 3);
  state.vblank_count = 1234;
  CHECK(state.vblank_count == 1234);
  puts("ok: PSP display state publication and VBlank counter");
  return 0;
}
