#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/ge.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

typedef struct DrawCapture {
  uint32_t calls;
  VitaMipsGePrimitive primitive;
} DrawCapture;

static int capture_draw(void *context, const VitaMipsGeState *state,
                        const VitaMipsGePrimitive *primitive)
{
  DrawCapture *capture = context;
  CHECK(state->vertex_type == primitive->vertex_type);
  capture->calls++;
  capture->primitive = *primitive;
  return 0;
}

static int reject_draw(void *context, const VitaMipsGeState *state,
                       const VitaMipsGePrimitive *primitive)
{
  (void)context;
  (void)state;
  (void)primitive;
  return -1;
}

int main(void)
{
  static const uint32_t list[] = {
    0x10080000u, /* BASE -> 0x08000000 */
    0x13000000u, /* OFFSET 0 */
    0x01040000u, /* VADDR -> 0x08040000 */
    0x1280019cu, /* RGBA8888 + float xyz + 2D */
    0x04030003u, /* three triangles vertices */
    0x0f001234u,
    0x0c000000u
  };
  static const uint32_t flow[] = { 0x08000000u };
  static const uint32_t overflow[] = {
    0x10ff0000u, 0x13ffffffu, 0x01ffffffu
  };
  VitaMipsGeState state;
  DrawCapture capture;

  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, list,
                           (uint32_t)(sizeof(list) / sizeof(list[0])),
                           capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 1u && state.primitive_count == 1u);
  CHECK(capture.primitive.type == 3u && capture.primitive.count == 3u);
  CHECK(capture.primitive.vertex_address == 0x08040000u);
  CHECK(capture.primitive.index_address == 0u);
  CHECK(capture.primitive.vertex_type == 0x0080019cu);
  CHECK(state.saw_finish && state.saw_end && state.finish_id == 0x1234u);
  CHECK(state.words_consumed == sizeof(list) / sizeof(list[0]));

  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, list, 5u, capture_draw, &capture) ==
        VITAMIPS_GE_DECODE_STALLED);
  CHECK(!state.saw_finish && !state.saw_end && state.words_consumed == 5u);

  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, flow, 1u, 0, 0) ==
        VITAMIPS_GE_DECODE_UNSUPPORTED_FLOW);
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, overflow, 3u, 0, 0) ==
        VITAMIPS_GE_DECODE_ADDRESS_OVERFLOW);
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, list,
                           (uint32_t)(sizeof(list) / sizeof(list[0])),
                           reject_draw, 0) == VITAMIPS_GE_DECODE_DRAW_FAILED);
  CHECK(vitamips_ge_decode(0, list, 1u, 0, 0) ==
        VITAMIPS_GE_DECODE_INVALID);
  CHECK(vitamips_ge_decode(&state, list, 0u, 0, 0) ==
        VITAMIPS_GE_DECODE_INVALID);

  puts("ok: PSP GE list state, stall, flow and draw events");
  return 0;
}
