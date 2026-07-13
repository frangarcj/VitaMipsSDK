#include <stdint.h>
#include <stdio.h>

#include <vitamips/display.h>
#include <vitamips/display_model.h>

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
  VitaMipsDisplayModel model = {0};
  const VitaMipsDisplayConfig *selected;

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

  input.framebuffer = 0xa8200000u;
  input.sync = 0;
  input.activate_vcount = 100;
  vitamips_display_model_set(&model, &input);
  CHECK(model.active.framebuffer == 0xa8200000u);
  CHECK(!model.pending_valid);

  input.framebuffer = 0xa8300000u;
  input.sync = 1;
  input.activate_vcount = 101;
  vitamips_display_model_set(&model, &input);
  CHECK(model.active.framebuffer == 0xa8200000u);
  CHECK(model.pending_valid);
  selected = vitamips_display_model_get(&model, 0);
  CHECK(selected->framebuffer == 0xa8200000u);
  selected = vitamips_display_model_get(&model, 1);
  CHECK(selected->framebuffer == 0xa8300000u);
  CHECK(!vitamips_display_model_commit(&model, 100));
  CHECK(vitamips_display_model_commit(&model, 101));
  CHECK(model.active.framebuffer == 0xa8300000u);
  CHECK(!model.pending_valid);

  /* uint32 VCount wrap follows the same signed-distance rule as Sony-style
     monotonic counters. */
  input.framebuffer = 0xa8400000u;
  input.activate_vcount = 1;
  vitamips_display_model_set(&model, &input);
  CHECK(!vitamips_display_model_commit(&model, 0xffffffffu));
  CHECK(vitamips_display_model_commit(&model, 1));
  puts("ok: PSP/native display config and atomic VBlank timing");
  return 0;
}
