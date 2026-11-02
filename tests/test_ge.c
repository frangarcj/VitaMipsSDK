#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/ge.h>
#include <vitamips/arm/services/ge.h>
#include <vitamips/rpc_contract.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

typedef struct DrawCapture {
  uint32_t calls;
  uint32_t begins;
  uint32_t ends;
  uint32_t idle_waits;
  int idle_result;
  VitaMipsGePrimitive primitive;
  uint32_t *mapped;
  uint32_t mapped_offset;
  uint32_t mapped_size;
  uint32_t invalidated;
  VitaMipsGeRasterState raster;
  VitaMipsGeRasterState raster_history[8];
  VitaMipsGeTextureState texture_history[8];
  VitaMipsGeLightingState lighting_history[8];
} DrawCapture;

static int capture_begin(void *context)
{
  DrawCapture *capture = context;
  capture->begins++;
  return 0;
}

static int capture_end(void *context)
{
  DrawCapture *capture = context;
  capture->ends++;
  return 0;
}

static uint32_t fake_last_fence(void *context)
{
  (void)context;
  return 0x1234u;
}

static int capture_wait_idle(void *context)
{
  DrawCapture *capture = context;
  capture->idle_waits++;
  return capture->idle_result;
}

static int capture_draw(void *context, const VitaMipsGeState *state,
                        const VitaMipsGePrimitive *primitive)
{
  if (primitive->type >= VITAMIPS_GE_DRAW_BEZIER)
    return 0;
  DrawCapture *capture = context;
  if (state->vertex_type != primitive->vertex_type || capture->calls >= 8u)
    return -1;
  capture->raster_history[capture->calls] = state->raster;
  capture->texture_history[capture->calls] = state->texture;
  capture->lighting_history[capture->calls] = state->lighting;
  capture->calls++;
  capture->primitive = *primitive;
  capture->raster = state->raster;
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

static void *map_offset(void *context, uint32_t offset, uint32_t size)
{
  DrawCapture *capture = context;
  capture->mapped_offset = offset;
  capture->mapped_size = size;
  return capture->mapped;
}

typedef struct ResolveHarness {
  const uint32_t *words;
  uint32_t address;
  uint32_t count;
  uint32_t window;
  uint32_t calls;
} ResolveHarness;

static const uint32_t *harness_resolve(void *context, uint32_t address,
                                       uint32_t *limit)
{
  ResolveHarness *harness = context;
  uint32_t index;
  uint32_t remaining;
  harness->calls++;
  if (address < harness->address || ((address - harness->address) & 3u) != 0u)
    return 0;
  index = (address - harness->address) / 4u;
  if (index >= harness->count)
    return 0;
  remaining = harness->count - index;
  *limit = remaining > harness->window ? harness->window : remaining;
  return harness->words + index;
}

typedef struct FakeCdram {
  uint8_t *bytes;
  uint32_t size;
  uint32_t draws;
  uint32_t invalidates;
  uint32_t writebacks;
  uint32_t begins;
  uint32_t ends;
  uint32_t suspends;
  uint32_t resumes;
} FakeCdram;

static int fake_begin(void *context)
{
  ((FakeCdram *)context)->begins++;
  return 0;
}

static int fake_end(void *context)
{
  ((FakeCdram *)context)->ends++;
  return 0;
}

static int fake_suspend(void *context)
{
  ((FakeCdram *)context)->suspends++;
  return 0;
}

static int fake_resume(void *context)
{
  ((FakeCdram *)context)->resumes++;
  return 0;
}

static void *fake_map(void *context, uint32_t offset, uint32_t size)
{
  FakeCdram *cdram = context;
  if (offset > cdram->size || size > cdram->size - offset)
    return 0;
  return cdram->bytes + offset;
}

static void fake_invalidate(void *context, void *address, uint32_t size)
{
  FakeCdram *cdram = context;
  (void)address;
  (void)size;
  cdram->invalidates++;
}

static void fake_writeback(void *context, void *address, uint32_t size)
{
  FakeCdram *cdram = context;
  (void)address;
  (void)size;
  cdram->writebacks++;
}

static int fake_draw(void *context, const VitaMipsGeState *state,
                     const VitaMipsGePrimitive *primitive)
{
  FakeCdram *cdram = context;
  (void)state;
  (void)primitive;
  cdram->draws++;
  return 0;
}

static void invalidate(void *context, void *address, uint32_t size)
{
  DrawCapture *capture = context;
  if (address != capture->mapped || size != capture->mapped_size) {
    capture->invalidated = UINT32_MAX;
    return;
  }
  capture->invalidated++;
}

int main(void)
{
  {
    VitaMipsGeRasterState depth_raster;
    memset(&depth_raster, 0, sizeof(depth_raster));
    depth_raster.depth_write_enabled = 1u;
    CHECK(!vitamips_ge_depth_write_enabled(&depth_raster));
    depth_raster.depth_test_enabled = 1u;
    CHECK(vitamips_ge_depth_write_enabled(&depth_raster));
    depth_raster.depth_write_enabled = 0u;
    CHECK(!vitamips_ge_depth_write_enabled(&depth_raster));
  }

  float alpha_weights[8];
  static const uint32_t list[] = {
    0x10080000u, /* BASE -> 0x08000000 */
    0x13000000u, /* OFFSET 0 */
    0x01040000u, /* VADDR -> 0x08040000 */
    0x1280019cu, /* RGBA8888 + float xyz + 2D */
    0x04030003u, /* three triangles vertices */
    0x0f001234u,
    0x0c000000u
  };
  static const uint32_t flow[] = { 0x0a000000u };
  static const uint32_t bjump[] = { 0x09000000u };
  static const uint32_t call_list[] = {
    0x10080000u,             /* BASE -> 0x08000000 */
    0x0a040020u,             /* CALL -> 0x08040020 (index 8) */
    0x01040100u,             /* VADDR resumed after RET */
    0x1280019cu,
    0x04030003u,
    0x0f000000u,
    0x0c000000u,
    0x00000000u,             /* never executed */
    0x0e0100aau,             /* SIGNAL SUSPEND id 0xaa */
    0x0c000000u,             /* signal END */
    0x0b000000u              /* RET */
  };
  static const uint32_t call_overflow[] = {
    0x10080000u,             /* BASE */
    0x0a04000cu,             /* CALL -> index 3 */
    0x0c000000u,
    0x0a040014u,             /* CALL -> index 5 */
    0x0c000000u,
    0x0a04001cu,             /* CALL -> index 7: hardware has RADR1/RADR2 */
    0x0c000000u,
    0x0b000000u
  };
  static const uint32_t ret_underflow[] = { 0x0b000000u, 0x0c000000u };
  static const uint32_t signal_continue[] = {
    0x0e0200bbu, 0x0c000000u, 0x0f000000u, 0x0c000000u
  };
  static const uint32_t signal_bad_pair[] = {
    0x0e0100aau, 0x00000000u, 0x0c000000u
  };
  static const uint32_t signal_pause[] = {
    0x0e0300ccu, 0x0c000000u
  };
  static const uint32_t root_call_out[] = {
    0x10080000u,             /* BASE */
    0x0a050000u,             /* CALL -> 0x08050000 (resolver) */
    0x01040100u,             /* VADDR resumed after RET */
    0x1280019cu,
    0x04030003u,
    0x0f000000u,
    0x0c000000u
  };
  static const uint32_t resolved_sub[] = {
    0x00000000u,             /* NOP */
    0x00000000u,             /* NOP: forces a window refresh at index 2 */
    0x13000100u,             /* OFFSET 0x10000 inside the callee */
    0x0e020007u,             /* SIGNAL CONTINUE id 7 */
    0x0c000000u,             /* signal END */
    0x0b000000u              /* RET restores the caller OFFSET */
  };
  /* The exact words sceGuFog(near=6, far=10, 0x181008) plus GU_FOG emit:
     color 0xCF, far 0xCD (float24 10.0), slope 0xCE (float24 0.25). */
  static const uint32_t fog_list[] = {
    0x1f000001u,
    0xcf181008u,
    0xcd412000u,
    0xce3e8000u,
    0x0f000000u, 0x0c000000u
  };
  static const uint32_t stream_list[] = {
    0x10080000u,             /* BASE */
    0x01040100u,             /* VADDR */
    0x1280019cu,             /* VTYPE */
    0x04030003u,             /* PRIM in the first segment */
    0x0e010033u,             /* SIGNAL SUSPEND id 0x33 */
    0x0c000000u,             /* signal END; stall boundary after word 6 */
    0x04030003u,             /* PRIM in the continuation segment */
    0x0f000088u,             /* FINISH id 0x88 */
    0x0c000000u
  };
  static const uint32_t jumped[] = {
    0x10080000u, 0x08040010u, 0xdeadbeefu, 0xcafebabeu,
    0x01040100u, 0x1280019cu, 0x04030003u, 0x0f000000u,
    0x0c000000u
  };
  static const uint32_t bad_jump[] = { 0x10080000u, 0x08050000u };
  static const uint32_t overflow[] = {
    0x10ff0000u, 0x13ffffffu, 0x01ffffffu
  };
  static const uint32_t raster_list[] = {
    0x15000000u, 0x16043ddfu,
    0x42437000u, 0x43c30800u, 0x4446ffffu,
    0x45450000u, 0x46450000u, 0x4746ffffu,
    0x4c007100u, 0x4d007780u,
    0xd4006020u, 0xd503dd9fu,
    0x1d000001u, 0x9b000000u,
    0x22000001u, 0xdb80a504u,
    0x24000001u, 0xdca55a03u, 0xdd020503u,
    0x21000001u, 0xdf000320u, 0xe0123456u, 0xe1654321u,
    0x23000001u, 0xde000007u, 0xe7000000u,
    0xd6000000u, 0xd700ffffu,
    0x10080000u, 0x01040000u, 0x1280019cu, 0x04030003u,
    0x0f000000u, 0x0c000000u
  };
  /* FBP 0x9c/FBW 0x9d publish frame_address=0x04123456 (low24 via FBP,
     high byte + stride 512 via FBW); ZBP 0x9e/ZBW 0x9f publish
     depth_address=0x04654321 (high byte + stride 256) the exact same way. */
  static const uint32_t frame_depth_list[] = {
    0x9c123456u, 0x9d040200u,
    0x9e654321u, 0x9f040100u,
    0x10080000u, 0x01040000u, 0x1280019cu, 0x04030003u,
    0x0f000000u, 0x0c000000u
  };
  static const uint32_t clear_list[] = {
    0xd3000701u, 0x10080000u, 0x01040100u, 0x1280011cu,
    0x04060002u, 0xd3000000u, 0x0f000000u, 0x0c000000u
  };
  static const uint32_t raster_sequence[] = {
    0x1280019cu,
    0x1d000001u, 0x9b000000u, 0x23000000u, 0x04030003u,
    0x1d000000u, 0x23000001u, 0xde000007u, 0xe7000000u,
    0x04030003u, 0x04030003u, 0x0f000000u, 0x0c000000u
  };
  static const uint32_t stage_sequence[] = {
    0x1280019cu, 0x1e000001u, 0x17000001u, 0x04030003u,
    0x1e000000u, 0x17000000u, 0x04030003u,
    0x0f000000u, 0x0c000000u
  };
  static const uint32_t lighting_list[] = {
    0x17000001u, 0x18000001u, 0x19000001u,
    0x53000003u,
    0x54010203u, 0x55040506u, 0x56070809u, 0x570a0b0cu,
    0x5800007fu, 0x5b408000u,
    0x5c101820u, 0x5d0000e0u, 0x5e000000u,
    0x5f000000u,
    0x633f8000u, 0x64000000u, 0x65bf8000u,
    0x6f3f8000u, 0x70000000u, 0x71bf8000u,
    0x723f0000u, 0x73000000u, 0x743f8000u,
    0x75000000u, 0x763f8000u, 0x77000000u,
    0x78bf8000u, 0x79000000u, 0x7a3f0000u,
    0x7b3f8000u, 0x7c3f0000u, 0x7d3e8000u,
    0x7e400000u, 0x7f3f8000u, 0x803f0000u,
    0x81408000u, 0x82400000u, 0x833f8000u,
    0x84410000u, 0x85408000u, 0x86400000u,
    0x873f8000u, 0x88400000u, 0x89408000u, 0x8a410000u,
    0x8b3e8000u, 0x8c3f0000u, 0x8d3f4000u, 0x8e3f8000u,
    0x8f112233u, 0x90445566u, 0x91778899u,
    0x60000000u, 0x663f0000u, 0x67000000u, 0x683f8000u,
    0x93abcdefu,
    0x61000002u,
    0x120001e0u, 0x04040004u, 0x0f000000u, 0x0c000000u
  };
  static const uint32_t matrix_list[] = {
    0x3a000000u,
    0x3b3f8000u, 0x3b000000u, 0x3b000000u,
    0x3b000000u, 0x3b3f8000u, 0x3b000000u,
    0x3b000000u, 0x3b000000u, 0x3b3f8000u,
    0x3b400000u, 0x3bc00000u, 0x3b408000u,
    0x3e000000u,
    0x3f3f0000u, 0x3f000000u, 0x3f000000u, 0x3f000000u,
    0x3f000000u, 0x3f3f0000u, 0x3f000000u, 0x3f000000u,
    0x3f000000u, 0x3f000000u, 0x3f3f8000u, 0x3f000000u,
    0x3f000000u, 0x3f000000u, 0x3f000000u, 0x3f3f8000u,
    0x0f000000u, 0x0c000000u
  };
  static const uint32_t texture_list[] = {
    0x1e000001u,             /* GU_TEXTURE_2D */
    0xa0600000u,             /* mip 0 low address -> 0x08600000 */
    0xa8080040u,             /* high address + buffer width 64 */
    0xb8000606u,             /* 64 x 64 */
    0xc0000101u,             /* texture matrix, project from UV */
    0xc1000203u,             /* environment U=light 2, V=light 3 */
    0xc2000000u,             /* one linear mip, private CLUT */
    0xc3000003u,             /* GU_PSM_8888 */
    0xc6000101u,             /* linear min/mag */
    0xc7000101u,             /* clamp U/V */
    0xc8e80002u,             /* slope LOD, bias -24/16 */
    0xc9000103u,             /* GU_TFX_REPLACE + GU_TCC_RGBA */
    0xb0700000u, 0xb1080000u, /* CLUT address -> 0x08700000 */
    0xc4000120u,             /* low 6 bits: 32 blocks = 1024 bytes */
    0xc500ff03u,             /* 8888, shift 0, mask 255, start 0 */
    0xcb000000u,             /* sceGuTexFlush */
    0xd03fc000u,             /* mip slope 1.5 */
    0x483f8000u, 0x493f8000u, /* scale 1,1 */
    0x4a3e8000u, 0x4bbf0000u, /* offset .25,-.5 */
    0x04030003u, 0x0f000000u, 0x0c000000u
  };
  VitaMipsGeState state;
  VitaMipsArmGeService service;
  VitaMipsKermitRequest request;
  DrawCapture capture;
  uint64_t response;

  CHECK(vitamips_ge_mips_producer_alias(0x08040000u) == 0x48040000u);
  CHECK(vitamips_ge_mips_producer_alias(0x08640000u) == 0x88640000u);
  CHECK(vitamips_ge_mips_producer_alias(0x88040000u) == 0x88040000u);
  CHECK(vitamips_ge_mips_producer_alias(0xc8040000u) == 0xc8040000u);
  CHECK(vitamips_ge_mips_producer_alias(0x08900000u) == 0x48900000u);
  CHECK(vitamips_ge_user_ram_list(0x08900000u));
  CHECK(vitamips_ge_user_ram_list(0x48900000u));
  CHECK(!vitamips_ge_user_ram_list(0x88900000u));
  CHECK(!vitamips_ge_user_ram_list(0x08640000u));
  CHECK(vitamips_ge_direct_list_range(0x08040000u, 4u));
  CHECK(vitamips_ge_direct_list_range(0x080bfffcu, 4u));
  CHECK(!vitamips_ge_direct_list_range(0x080c0000u, 4u));
  CHECK(!vitamips_ge_direct_list_range(0x08040000u, 0u));
  CHECK(!vitamips_ge_direct_list_range(0x08040000u, 0xffffffffu));
  CHECK(!vitamips_ge_direct_list_range(0xffffffffu, 4u));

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

  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, raster_list,
            (uint32_t)(sizeof(raster_list) / sizeof(raster_list[0])),
            capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 1u);
  CHECK(capture.raster.viewport_x_scale == 240.0f);
  CHECK(capture.raster.viewport_y_scale == -136.0f);
  CHECK(capture.raster.viewport_z_scale == 32767.5f);
  CHECK(capture.raster.viewport_x_center == 2048.0f &&
        capture.raster.viewport_y_center == 2048.0f);
  CHECK(capture.raster.offset_x == 0x7100u &&
        capture.raster.offset_y == 0x7780u);
  CHECK(capture.raster.region_x2 == 479u &&
        capture.raster.region_y2 == 271u);
  CHECK(capture.raster.scissor_x1 == 32u &&
        capture.raster.scissor_y1 == 24u &&
        capture.raster.scissor_x2 == 415u &&
        capture.raster.scissor_y2 == 247u);
  CHECK(capture.raster.cull_enabled &&
        capture.raster.cull_direction == 0u);
  CHECK(capture.raster.depth_test_enabled &&
        capture.raster.depth_func == 7u &&
        capture.raster.depth_write_enabled);
  CHECK(capture.raster.alpha_test_enabled &&
        capture.raster.alpha_func == 4u &&
        capture.raster.alpha_ref == 0xa5u &&
        capture.raster.alpha_mask == 0x80u);
  CHECK(capture.raster.stencil_test_enabled &&
        capture.raster.stencil_func == 3u &&
        capture.raster.stencil_ref == 0x5au &&
        capture.raster.stencil_mask == 0xa5u &&
        capture.raster.stencil_fail == 3u &&
        capture.raster.stencil_zfail == 5u &&
        capture.raster.stencil_zpass == 2u);
  CHECK(capture.raster.blend_enabled &&
        capture.raster.blend_op == 3u &&
        capture.raster.blend_src == 0u &&
        capture.raster.blend_dst == 2u &&
        capture.raster.blend_fixed_src == 0x123456u &&
        capture.raster.blend_fixed_dst == 0x654321u);
  CHECK(capture.raster.min_depth == 0u &&
        capture.raster.max_depth == 65535u);

  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, frame_depth_list,
            (uint32_t)(sizeof(frame_depth_list) / sizeof(frame_depth_list[0])),
            capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 1u);
  CHECK(capture.raster.frame_address == 0x04123456u &&
        capture.raster.frame_stride == 512u);
  CHECK(capture.raster.depth_address == 0x04654321u &&
        capture.raster.depth_stride == 256u);
  /* The register file, including ZBP/ZBW like FBP/FBW, belongs to the
     service and persists across begin_list: only execution-local counters
     reset. */
  vitamips_ge_state_begin_list(&state);
  CHECK(state.raster.frame_address == 0x04123456u &&
        state.raster.frame_stride == 512u);
  CHECK(state.raster.depth_address == 0x04654321u &&
        state.raster.depth_stride == 256u);

  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, clear_list,
            (uint32_t)(sizeof(clear_list) / sizeof(clear_list[0])),
            capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 1u && capture.raster.clear_enabled &&
        capture.raster.clear_flags == 7u);
  CHECK(capture.primitive.type == 6u && capture.primitive.count == 2u &&
        capture.primitive.vertex_type == VITAMIPS_GE_VTYPE_CLEAR_2D);
  CHECK(!state.raster.clear_enabled && state.raster.clear_flags == 0u);

  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, raster_sequence,
            (uint32_t)(sizeof(raster_sequence) / sizeof(raster_sequence[0])),
            capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 3u && state.primitive_count == 3u);
  CHECK(capture.raster_history[0].cull_enabled &&
        capture.raster_history[0].cull_direction == 0u &&
        !capture.raster_history[0].depth_test_enabled);
  CHECK(!capture.raster_history[1].cull_enabled &&
        capture.raster_history[1].depth_test_enabled &&
        capture.raster_history[1].depth_func == 7u &&
        capture.raster_history[1].depth_write_enabled);
  CHECK(!capture.raster_history[2].cull_enabled &&
        capture.raster_history[2].depth_test_enabled &&
        capture.raster_history[2].depth_func == 7u &&
        capture.raster_history[2].depth_write_enabled);

  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, stage_sequence,
            (uint32_t)(sizeof(stage_sequence) / sizeof(stage_sequence[0])),
            capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 2u &&
        capture.raster_history[0].texture_enabled &&
        capture.raster_history[0].lighting_enabled &&
        !capture.raster_history[1].texture_enabled &&
        !capture.raster_history[1].lighting_enabled);

  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, lighting_list,
            (uint32_t)(sizeof(lighting_list) / sizeof(lighting_list[0])),
            capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 1u &&
        capture.raster_history[0].lighting_enabled);
  CHECK(capture.lighting_history[0].color_material == 3u &&
        capture.lighting_history[0].material_emissive == 0x010203u &&
        capture.lighting_history[0].material_ambient == 0x040506u &&
        capture.lighting_history[0].material_diffuse == 0x070809u &&
        capture.lighting_history[0].material_specular == 0x0a0b0cu &&
        capture.lighting_history[0].material_specular_power == 4.0f &&
        capture.lighting_history[0].material_alpha == 0x7fu &&
        capture.lighting_history[0].ambient_color == 0x101820u &&
        capture.lighting_history[0].ambient_alpha == 0xe0u &&
        capture.lighting_history[0].mode == 0u);
  CHECK(capture.lighting_history[0].light[0].enabled &&
        capture.lighting_history[0].light[0].type == 0u &&
        capture.lighting_history[0].light[0].kind == 0u &&
        capture.lighting_history[0].light[0].position[0] == 1.0f &&
        capture.lighting_history[0].light[0].position[1] == 0.0f &&
        capture.lighting_history[0].light[0].position[2] == -1.0f &&
        capture.lighting_history[0].light[0].attenuation[0] == 1.0f &&
        capture.lighting_history[0].light[0].attenuation[1] == 0.5f &&
        capture.lighting_history[0].light[0].attenuation[2] == 0.25f &&
        capture.lighting_history[0].light[0].spot_direction[0] == 1.0f &&
        capture.lighting_history[0].light[0].spot_direction[1] == 0.0f &&
        capture.lighting_history[0].light[0].spot_direction[2] == -1.0f &&
        capture.lighting_history[0].light[0].spot_exponent == 1.0f &&
        capture.lighting_history[0].light[0].spot_cutoff == 0.25f &&
        capture.lighting_history[0].light[0].ambient_color == 0x112233u &&
        capture.lighting_history[0].light[0].diffuse_color == 0x445566u &&
        capture.lighting_history[0].light[0].specular_color == 0x778899u);
  CHECK(capture.lighting_history[0].light[1].enabled &&
        capture.lighting_history[0].light[1].type == 0u &&
        capture.lighting_history[0].light[1].kind == 0u &&
        capture.lighting_history[0].light[1].position[0] == 0.5f &&
        capture.lighting_history[0].light[1].position[1] == 0.0f &&
        capture.lighting_history[0].light[1].position[2] == 1.0f &&
        capture.lighting_history[0].light[1].attenuation[0] == 2.0f &&
        capture.lighting_history[0].light[1].attenuation[1] == 1.0f &&
        capture.lighting_history[0].light[1].attenuation[2] == 0.5f &&
        capture.lighting_history[0].light[1].spot_direction[0] == 0.5f &&
        capture.lighting_history[0].light[1].spot_direction[1] == 0.0f &&
        capture.lighting_history[0].light[1].spot_direction[2] == 1.0f &&
        capture.lighting_history[0].light[1].spot_exponent == 2.0f &&
        capture.lighting_history[0].light[1].spot_cutoff == 0.5f &&
        capture.lighting_history[0].light[1].diffuse_color == 0xabcdefu);
  CHECK(capture.lighting_history[0].light[2].attenuation[0] == 4.0f &&
        capture.lighting_history[0].light[2].kind == 2u &&
        capture.lighting_history[0].light[2].attenuation[1] == 2.0f &&
        capture.lighting_history[0].light[2].attenuation[2] == 1.0f &&
        capture.lighting_history[0].light[2].spot_direction[0] == 0.0f &&
        capture.lighting_history[0].light[2].spot_direction[1] == 1.0f &&
        capture.lighting_history[0].light[2].spot_direction[2] == 0.0f &&
        capture.lighting_history[0].light[2].spot_exponent == 4.0f &&
        capture.lighting_history[0].light[2].spot_cutoff == 0.75f &&
        capture.lighting_history[0].light[3].attenuation[0] == 8.0f &&
        capture.lighting_history[0].light[3].attenuation[1] == 4.0f &&
        capture.lighting_history[0].light[3].attenuation[2] == 2.0f &&
        capture.lighting_history[0].light[3].spot_direction[0] == -1.0f &&
        capture.lighting_history[0].light[3].spot_direction[1] == 0.0f &&
        capture.lighting_history[0].light[3].spot_direction[2] == 0.5f &&
        capture.lighting_history[0].light[3].spot_exponent == 8.0f &&
        capture.lighting_history[0].light[3].spot_cutoff == 1.0f);

  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, texture_list,
            (uint32_t)(sizeof(texture_list) / sizeof(texture_list[0])),
            capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 1u && capture.raster_history[0].texture_enabled);
  CHECK(capture.texture_history[0].address[0] == 0x08600000u &&
        capture.texture_history[0].buffer_width[0] == 64u &&
        capture.texture_history[0].width[0] == 64u &&
        capture.texture_history[0].height[0] == 64u);
  CHECK(capture.texture_history[0].pixel_format == 3u &&
        capture.texture_history[0].map_mode == 1u &&
        capture.texture_history[0].projection_mode == 1u &&
        capture.texture_history[0].shade_u_light == 2u &&
        capture.texture_history[0].shade_v_light == 3u &&
        capture.texture_history[0].max_mip_level == 0u &&
        !capture.texture_history[0].swizzled &&
        capture.texture_history[0].min_filter == 1u &&
        capture.texture_history[0].mag_filter == 1u &&
        capture.texture_history[0].level_mode == 2u &&
        capture.texture_history[0].level_bias_16 == -24 &&
        capture.texture_history[0].level_slope == 1.5f &&
        capture.texture_history[0].wrap_u == 1u &&
        capture.texture_history[0].wrap_v == 1u &&
        capture.texture_history[0].function == 3u &&
        capture.texture_history[0].component == 1u &&
        capture.texture_history[0].flush_sequence == 1u);
  CHECK(capture.texture_history[0].clut_address == 0x08700000u &&
        capture.texture_history[0].clut_blocks == 32u &&
        capture.texture_history[0].clut_format == 3u &&
        capture.texture_history[0].clut_shift == 0u &&
        capture.texture_history[0].clut_mask == 255u &&
        capture.texture_history[0].clut_start == 0u);
  CHECK(capture.texture_history[0].scale_u == 1.0f &&
        capture.texture_history[0].scale_v == 1.0f &&
        capture.texture_history[0].offset_u == 0.25f &&
        capture.texture_history[0].offset_v == -0.5f);

  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, matrix_list,
            (uint32_t)(sizeof(matrix_list) / sizeof(matrix_list[0])),
            0, 0) == VITAMIPS_GE_DECODE_OK);
  CHECK(state.model_matrix[0] == 1.0f &&
        state.model_matrix[4] == 1.0f &&
        state.model_matrix[8] == 1.0f);
  CHECK(state.model_matrix[9] == 2.0f &&
        state.model_matrix[10] == -2.0f &&
        state.model_matrix[11] == 4.0f);
  CHECK(state.projection_matrix[0] == 0.5f &&
        state.projection_matrix[5] == 0.5f &&
        state.projection_matrix[10] == 1.0f &&
        state.projection_matrix[15] == 1.0f);
  CHECK(state.matrix_cursor[2] == 12u && state.matrix_cursor[0] == 16u);

  state.raster.depth_func = 6u;
  state.saw_end = 1u;
  state.primitive_count = 9u;
  vitamips_ge_state_begin_list(&state);
  CHECK(state.raster.depth_func == 6u && !state.saw_end &&
        state.primitive_count == 0u);

  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  state.list_address = 0x08040000u;
  CHECK(vitamips_ge_decode(
            &state, jumped,
            (uint32_t)(sizeof(jumped) / sizeof(jumped[0])),
            capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 1u &&
        capture.primitive.vertex_address == 0x08040100u);

  vitamips_ge_state_init(&state);
  state.list_address = 0x08040000u;
  CHECK(vitamips_ge_decode(&state, bad_jump, 2u, 0, 0) ==
        VITAMIPS_GE_DECODE_BAD_FLOW_TARGET);

  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, list, 5u, capture_draw, &capture) ==
        VITAMIPS_GE_DECODE_STALLED);
  CHECK(!state.saw_finish && !state.saw_end && state.words_consumed == 5u);

  /* Fog state reversed from sceGuFog and the sceGuEnable table. */
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, fog_list,
            (uint32_t)(sizeof(fog_list) / sizeof(fog_list[0])),
            0, 0) == VITAMIPS_GE_DECODE_OK);
  CHECK(state.raster.fog_enabled == 1u);
  CHECK(state.raster.fog_color == 0x181008u);
  CHECK(state.raster.fog_far == 10.0f);
  CHECK(state.raster.fog_slope == 0.25f);

  /* CALL without a root address or resolver has no legal target. */
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, flow, 1u, 0, 0) ==
        VITAMIPS_GE_DECODE_BAD_FLOW_TARGET);
  /* BJUMP branches while the bounding-box flag is clear; here to nowhere. */
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, bjump, 1u, 0, 0) ==
        VITAMIPS_GE_DECODE_BAD_FLOW_TARGET);

  /* CALL/RET inside the submitted range, with a SUSPEND signal pair in the
     called span. */
  memset(&capture, 0, sizeof(capture));
  vitamips_ge_state_init(&state);
  state.list_address = 0x08040000u;
  CHECK(vitamips_ge_decode(
            &state, call_list,
            (uint32_t)(sizeof(call_list) / sizeof(call_list[0])),
            capture_draw, &capture) == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.calls == 1u &&
        capture.primitive.vertex_address == 0x08040100u);
  CHECK(state.call_depth == 0u && state.signal_count == 1u);
  CHECK(state.signal_events[0] == 0x0100aau);
  CHECK(vitamips_ge_signal_behavior(state.signal_events[0]) ==
        VITAMIPS_GE_SIGNAL_SUSPEND);
  CHECK(vitamips_ge_signal_id(state.signal_events[0]) == 0xaau);
  CHECK(state.saw_finish && state.saw_end && state.words_consumed == 10u);

  /* The hardware stack is RADR1/RADR2: a third nested CALL does nothing and the
     list carries on after it, up to the END at index 6. */
  vitamips_ge_state_init(&state);
  state.list_address = 0x08040000u;
  CHECK(vitamips_ge_decode(
            &state, call_overflow,
            (uint32_t)(sizeof(call_overflow) / sizeof(call_overflow[0])),
            0, 0) == VITAMIPS_GE_DECODE_OK);
  /* BASE, three CALLs and END. */
  CHECK(state.call_depth == 2u && state.saw_end && state.words_consumed == 5u);
  /* A RET with nothing to return to does nothing either. */
  vitamips_ge_state_init(&state);
  state.list_address = 0x08040000u;
  CHECK(vitamips_ge_decode(&state, ret_underflow, 2u, 0, 0) ==
        VITAMIPS_GE_DECODE_OK);
  CHECK(state.call_depth == 0u && state.saw_end && state.words_consumed == 2u);

  /* TSIZE keeps the width in its low nibble and the height above it. */
  {
    static const uint32_t size_list[] = { 0xb8000809u, 0x0c000000u };
    vitamips_ge_state_init(&state);
    CHECK(vitamips_ge_decode(&state, size_list, 2u, 0, 0) == VITAMIPS_GE_DECODE_OK);
    CHECK(state.texture.width[0] == 512u && state.texture.height[0] == 256u);
  }

  /* SIGNAL pairs: CONTINUE is recorded, execution continues to FINISH/END. */
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, signal_continue,
            (uint32_t)(sizeof(signal_continue) / sizeof(signal_continue[0])),
            0, 0) == VITAMIPS_GE_DECODE_OK);
  CHECK(state.signal_count == 1u &&
        state.signal_events[0] == 0x0200bbu && state.saw_finish);
  CHECK(state.words_consumed == 4u);
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, signal_bad_pair,
            (uint32_t)(sizeof(signal_bad_pair) / sizeof(signal_bad_pair[0])),
            0, 0) == VITAMIPS_GE_DECODE_BAD_SIGNAL);
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(
            &state, signal_pause,
            (uint32_t)(sizeof(signal_pause) / sizeof(signal_pause[0])),
            0, 0) == VITAMIPS_GE_DECODE_STALLED);
  /* A stall between SIGNAL and its END leaves the SIGNAL unexecuted. */
  vitamips_ge_state_init(&state);
  state.list_address = 0x08040000u;
  CHECK(vitamips_ge_decode(&state, signal_continue, 1u, 0, 0) ==
        VITAMIPS_GE_DECODE_STALLED);
  CHECK(state.words_consumed == 0u && state.signal_count == 0u);

  /* CALL outside the submitted range goes through the resolver; a short
     window forces continuation refreshes and RET restores OFFSET. */
  {
    ResolveHarness harness;
    VitaMipsGeExec exec;
    memset(&exec, 0, sizeof(exec));
    memset(&harness, 0, sizeof(harness));
    harness.words = resolved_sub;
    harness.address = 0x08050000u;
    harness.count = (uint32_t)(sizeof(resolved_sub) / sizeof(resolved_sub[0]));
    harness.window = 2u;
    exec.resolve = harness_resolve;
    exec.resolve_context = &harness;
    memset(&capture, 0, sizeof(capture));
    vitamips_ge_state_init(&state);
    state.list_address = 0x08040000u;
    CHECK(vitamips_ge_decode_exec(
              &state, root_call_out,
              (uint32_t)(sizeof(root_call_out) / sizeof(root_call_out[0])),
              capture_draw, &capture, &exec) == VITAMIPS_GE_DECODE_OK);
    CHECK(capture.calls == 1u &&
          capture.primitive.vertex_address == 0x08040100u);
    CHECK(harness.calls >= 3u);
    CHECK(state.signal_count == 1u && state.signal_events[0] == 0x020007u);
    CHECK(state.offset == 0u && state.call_depth == 0u);
    CHECK(state.saw_finish && state.saw_end);

    /* Without the resolver the same list must fail, not draw. */
    vitamips_ge_state_init(&state);
    state.list_address = 0x08040000u;
    CHECK(vitamips_ge_decode(
              &state, root_call_out,
              (uint32_t)(sizeof(root_call_out) / sizeof(root_call_out[0])),
              0, 0) == VITAMIPS_GE_DECODE_BAD_FLOW_TARGET);
  }

  /* Incremental stall: the second segment resumes at stall_pc and executes
     the remaining words exactly once. */
  {
    VitaMipsGeExec exec;
    memset(&exec, 0, sizeof(exec));
    memset(&capture, 0, sizeof(capture));
    vitamips_ge_state_init(&state);
    vitamips_ge_state_begin_list(&state);
    state.list_address = 0x08040000u;
    CHECK(vitamips_ge_decode(&state, stream_list, 6u, capture_draw,
                             &capture) == VITAMIPS_GE_DECODE_STALLED);
    CHECK(capture.calls == 1u && state.signal_count == 1u &&
          state.signal_events[0] == 0x010033u);
    CHECK(state.stall_pc == 0x08040000u + 6u * 4u);
    CHECK(!state.saw_finish && state.words_consumed == 6u);
    vitamips_ge_state_begin_segment(&state);
    exec.resume_pc = state.stall_pc;
    CHECK(vitamips_ge_decode_exec(
              &state, stream_list,
              (uint32_t)(sizeof(stream_list) / sizeof(stream_list[0])),
              capture_draw, &capture, &exec) == VITAMIPS_GE_DECODE_OK);
    CHECK(capture.calls == 2u && state.primitive_count == 2u);
    CHECK(state.signal_count == 0u && state.words_consumed == 3u);
    CHECK(state.saw_finish && state.finish_id == 0x88u && state.saw_end);
  }

  /* A PAUSE stops at the next FINISH, and resuming carries on to the one after. */
  {
    static const uint32_t pause_list[] = {
      0x0e030042u, 0x0c000000u, /* SIGNAL PAUSE, END */
      0x0f000011u, 0x0c000000u, /* FINISH, END: the handler runs and the list waits here */
      0x0f000022u, 0x0c000000u  /* FINISH, END: the list is done */
    };
    VitaMipsGeExec exec;
    memset(&exec, 0, sizeof(exec));
    exec.break_on_suspend = 1u;
    memset(&capture, 0, sizeof(capture));
    vitamips_ge_state_init(&state);
    vitamips_ge_state_begin_list(&state);
    state.list_address = 0x08040000u;
    CHECK(vitamips_ge_decode_exec(&state, pause_list, 6u, capture_draw, &capture, &exec) ==
          VITAMIPS_GE_DECODE_SUSPENDED);
    CHECK(state.signal_count == 1u && state.signal_events[0] == 0x030042u);
    CHECK(state.stall_pc == 0x08040000u + 4u * 4u);
    CHECK(!state.saw_finish && !state.saw_end);
    vitamips_ge_state_begin_segment(&state);
    exec.resume_pc = state.stall_pc;
    CHECK(vitamips_ge_decode_exec(&state, pause_list, 6u, capture_draw, &capture, &exec) ==
          VITAMIPS_GE_DECODE_OK);
    CHECK(state.signal_count == 0u && state.saw_finish && state.saw_end);
    CHECK(state.finish_id == 0x22u);
  }

  /* break_on_suspend stops the segment right after a SUSPEND pair even
     though more words were granted; resuming at the exact stall boundary
     reports the stall instead of resolving one-past-the-end memory. */
  {
    VitaMipsGeExec exec;
    memset(&exec, 0, sizeof(exec));
    exec.break_on_suspend = 1u;
    memset(&capture, 0, sizeof(capture));
    vitamips_ge_state_init(&state);
    vitamips_ge_state_begin_list(&state);
    state.list_address = 0x08040000u;
    CHECK(vitamips_ge_decode_exec(
              &state, stream_list,
              (uint32_t)(sizeof(stream_list) / sizeof(stream_list[0])),
              capture_draw, &capture, &exec) ==
          VITAMIPS_GE_DECODE_SUSPENDED);
    CHECK(capture.calls == 1u && state.signal_count == 1u &&
          state.signal_events[0] == 0x010033u);
    CHECK(state.stall_pc == 0x08040000u + 6u * 4u);
    vitamips_ge_state_begin_segment(&state);
    exec.resume_pc = state.stall_pc;
    CHECK(vitamips_ge_decode_exec(
              &state, stream_list,
              (uint32_t)(sizeof(stream_list) / sizeof(stream_list[0])),
              capture_draw, &capture, &exec) == VITAMIPS_GE_DECODE_OK);
    CHECK(capture.calls == 2u && state.saw_finish &&
          state.finish_id == 0x88u);

    /* SUSPEND pair as the last granted words. */
    vitamips_ge_state_begin_list(&state);
    state.list_address = 0x08040000u;
    exec.resume_pc = 0u;
    CHECK(vitamips_ge_decode_exec(&state, stream_list, 6u, capture_draw,
                                  &capture, &exec) ==
          VITAMIPS_GE_DECODE_SUSPENDED);
    CHECK(state.stall_pc == 0x08040000u + 6u * 4u);
    vitamips_ge_state_begin_segment(&state);
    exec.resume_pc = state.stall_pc;
    CHECK(vitamips_ge_decode_exec(&state, stream_list, 6u, capture_draw,
                                  &capture, &exec) ==
          VITAMIPS_GE_DECODE_STALLED);
    CHECK(state.words_consumed == 0u && state.stall_pc ==
          0x08040000u + 6u * 4u);
  }

  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, overflow, 3u, 0, 0) ==
        VITAMIPS_GE_DECODE_ADDRESS_OVERFLOW);
  vitamips_ge_state_init(&state);
  CHECK(vitamips_ge_decode(&state, list,
                           (uint32_t)(sizeof(list) / sizeof(list[0])),
                           reject_draw, 0) == VITAMIPS_GE_DECODE_OK);
  CHECK(state.rejected_draws == 1u && state.saw_end);
  CHECK(vitamips_ge_decode(0, list, 1u, 0, 0) ==
        VITAMIPS_GE_DECODE_INVALID);
  CHECK(vitamips_ge_decode(&state, list, 0u, 0, 0) ==
        VITAMIPS_GE_DECODE_INVALID);

  memset(&capture, 0, sizeof(capture));
  memset(&service, 0, sizeof(service));
  memset(&request, 0, sizeof(request));
  capture.mapped = (uint32_t *)(uintptr_t)list;
  service.map_offset = map_offset;
  service.invalidate = invalidate;
  service.begin_list = capture_begin;
  service.end_list = capture_end;
  service.draw = capture_draw;
  service.backend_context = &capture;
  request.command = VITAMIPS_GE_SUBMIT;
  request.args[0] = vitamips_ge_submit_metadata(7u, 0x40000u);
  request.args[1] = sizeof(list) / sizeof(list[0]);
  CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0);
  CHECK((int32_t)response == VITAMIPS_GE_DECODE_OK);
  CHECK((uint32_t)(response >> 32) == 1u);
  CHECK(capture.calls == 1u && capture.invalidated == 1u);
  CHECK(capture.begins == 1u && capture.ends == 1u);
  CHECK(service.last_result == VITAMIPS_GE_DECODE_OK);
  CHECK(service.last_word_count == sizeof(list) / sizeof(list[0]));
  CHECK(service.last_words_consumed == sizeof(list) / sizeof(list[0]));
  CHECK(service.last_primitive_count == 1u);
  CHECK(service.state_initialized == 1u);
  CHECK(capture.mapped_offset == 0x40000u &&
        capture.mapped_size == sizeof(list));

  capture.mapped = (uint32_t *)(uintptr_t)raster_list;
  request.args[0] = vitamips_ge_submit_metadata(8u, 0x50000u);
  request.args[1] = sizeof(raster_list) / sizeof(raster_list[0]);
  CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0);
  CHECK((int32_t)response == VITAMIPS_GE_DECODE_OK);
  CHECK(service.state.raster.cull_enabled &&
        service.state.raster.depth_func == 7u);

  capture.mapped = (uint32_t *)(uintptr_t)list;
  request.args[0] = vitamips_ge_submit_metadata(9u, 0x40000u);
  request.args[1] = sizeof(list) / sizeof(list[0]);
  CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0);
  CHECK((int32_t)response == VITAMIPS_GE_DECODE_OK);
  CHECK(capture.raster.cull_enabled && capture.raster.depth_func == 7u);
  CHECK(capture.begins == 3u && capture.ends == 3u);

  /* A list may run in any guest RAM, but not into the ARM's hole. */
  request.args[0] = vitamips_ge_submit_metadata(
      10u, VITAMIPS_GUEST_HOLE_OFFSET - 4u);
  request.args[1] = 2u;
  CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0 &&
        (int32_t)response == VITAMIPS_GE_DECODE_INVALID);
  request.command = VITAMIPS_GE_SUBMIT + 1u;
  CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0 &&
        (int32_t)response == VITAMIPS_GE_DECODE_INVALID);

  /* GPU-idle wait: body-less, never decodes, reports the backend wait. */
  {
    uint32_t begins = capture.begins;
    uint32_t primitives = service.last_primitive_count;
    request.command = VITAMIPS_GE_SUBMIT;
    request.args[0] = vitamips_ge_submit_metadata(11u, 0u);
    request.args[1] = 0u;
    request.args[2] = VITAMIPS_GE_SUBMIT_GPU_WAIT;
    CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0 &&
          (int32_t)response == VITAMIPS_GE_DECODE_OK &&
          (uint32_t)(response >> 32) == 0u);
    service.wait_idle = capture_wait_idle;
    CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0 &&
          (int32_t)response == VITAMIPS_GE_DECODE_OK);
    CHECK(capture.idle_waits == 1u);
    capture.idle_result = -1;
    CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0 &&
          (int32_t)response == VITAMIPS_GE_DECODE_DRAW_FAILED);
    CHECK(capture.idle_waits == 2u);
    capture.idle_result = 0;
    /* A wait never carries a list body or a continuation. */
    request.args[1] = 1u;
    CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0 &&
          (int32_t)response == VITAMIPS_GE_DECODE_INVALID);
    request.args[1] = 0u;
    request.args[2] = VITAMIPS_GE_SUBMIT_GPU_WAIT | 0x10000u;
    CHECK(vitamips_arm_ge_handle(&service, &request, &response) == 0 &&
          (int32_t)response == VITAMIPS_GE_DECODE_INVALID);
    CHECK(capture.idle_waits == 2u && capture.begins == begins &&
          service.last_primitive_count == primitives);
    service.wait_idle = 0;
    request.args[2] = 0u;
  }

  /* Service-level flow: signals before and inside a resolved CALL, plus the
     event block the MIPS queue consumes for its PSP callbacks. */
  {
    static uint32_t cdram_words[0x1000];
    static const uint32_t service_root[] = {
      0x10080000u,           /* BASE */
      0x0e010011u,           /* SIGNAL SUSPEND id 0x11 */
      0x0c000000u,
      0x0a002000u,           /* CALL -> 0x08002000 */
      0x01001800u,           /* VADDR resumed after RET */
      0x1280019cu,
      0x04030003u,
      0x0f000077u,           /* FINISH id 0x77 */
      0x0c000000u
    };
    static const uint32_t service_sub[] = {
      0x0e020022u,           /* SIGNAL CONTINUE id 0x22 */
      0x0c000000u,
      0x0b000000u            /* RET */
    };
    FakeCdram cdram;
    VitaMipsArmGeService flow_service;
    VitaMipsKermitRequest flow_request;
    const VitaMipsGeEventBlock *events;
    memset(&cdram, 0, sizeof(cdram));
    cdram.bytes = (uint8_t *)cdram_words;
    cdram.size = (uint32_t)sizeof(cdram_words);
    memcpy(cdram.bytes + 0x1000, service_root, sizeof(service_root));
    memcpy(cdram.bytes + 0x2000, service_sub, sizeof(service_sub));
    memset(&flow_service, 0, sizeof(flow_service));
    flow_service.map_offset = fake_map;
    flow_service.invalidate = fake_invalidate;
    flow_service.writeback = fake_writeback;
    flow_service.draw = fake_draw;
    flow_service.last_fence = fake_last_fence;
    flow_service.backend_context = &cdram;
    memset(&flow_request, 0, sizeof(flow_request));
    flow_request.command = VITAMIPS_GE_SUBMIT;
    flow_request.args[0] = vitamips_ge_submit_metadata(11u, 0x1000u);
    flow_request.args[1] = sizeof(service_root) / sizeof(service_root[0]);
    flow_request.args[3] = 0x3000u;
    CHECK(vitamips_arm_ge_handle(&flow_service, &flow_request,
                                 &response) == 0);
    CHECK((int32_t)response == VITAMIPS_GE_DECODE_OK);
    CHECK(cdram.draws == 1u);
    CHECK(flow_service.last_signal_count == 2u);
    events = (const VitaMipsGeEventBlock *)(void *)(cdram.bytes + 0x3000);
    CHECK(events->signal_count == 2u);
    CHECK(events->signals[0] == 0x010011u &&
          events->signals[1] == 0x020022u);
    CHECK(events->saw_finish == 1u && events->finish_id == 0x77u);
    CHECK(events->gpu_fence == 0x1234u);
    CHECK(cdram.writebacks == 1u);
    CHECK(cdram.invalidates >= 2u);
  }

  /* Service-level incremental stall: a continuation resumes the queue's
     context without re-running the executed prefix, the backend suspends
     instead of presenting, and a desynchronized continuation is invalid. */
  {
    static uint32_t stream_cdram[0x1000];
    FakeCdram cdram;
    VitaMipsArmGeService stream_service;
    VitaMipsKermitRequest stream_request;
    const VitaMipsGeEventBlock *events;
    memset(&cdram, 0, sizeof(cdram));
    cdram.bytes = (uint8_t *)stream_cdram;
    cdram.size = (uint32_t)sizeof(stream_cdram);
    memcpy(cdram.bytes + 0x1000, stream_list, sizeof(stream_list));
    memset(&stream_service, 0, sizeof(stream_service));
    stream_service.map_offset = fake_map;
    stream_service.invalidate = fake_invalidate;
    stream_service.writeback = fake_writeback;
    stream_service.begin_list = fake_begin;
    stream_service.end_list = fake_end;
    stream_service.suspend_list = fake_suspend;
    stream_service.resume_list = fake_resume;
    stream_service.draw = fake_draw;
    stream_service.backend_context = &cdram;
    memset(&stream_request, 0, sizeof(stream_request));
    stream_request.command = VITAMIPS_GE_SUBMIT;
    stream_request.args[0] = vitamips_ge_submit_metadata(20u, 0x1000u);
    stream_request.args[1] = 6u;
    stream_request.args[2] = 2u;
    stream_request.args[3] = 0x3000u;
    CHECK(vitamips_arm_ge_handle(&stream_service, &stream_request,
                                 &response) == 0);
    /* The resumable context enables break_on_suspend, so the SUSPEND pair
       stops the segment even before the stall. */
    CHECK((int32_t)response == VITAMIPS_GE_DECODE_SUSPENDED);
    CHECK(cdram.draws == 1u && cdram.begins == 1u);
    CHECK(cdram.suspends == 1u && cdram.ends == 0u);
    CHECK(stream_service.contexts[1].active == 1u &&
          stream_service.contexts[1].resume_pc ==
              0x08001000u + 6u * 4u);
    events = (const VitaMipsGeEventBlock *)(void *)(cdram.bytes + 0x3000);
    CHECK(events->signal_count == 1u && events->signals[0] == 0x010033u);
    CHECK(events->saw_finish == 0u);

    /* A continuation for a different list offset must be rejected. */
    stream_request.args[0] = vitamips_ge_submit_metadata(21u, 0x2000u);
    stream_request.args[2] = 2u | 0x10000u;
    CHECK(vitamips_arm_ge_handle(&stream_service, &stream_request,
                                 &response) == 0);
    CHECK((int32_t)response == VITAMIPS_GE_DECODE_INVALID);
    CHECK(stream_service.contexts[1].active == 1u);

    stream_request.args[0] = vitamips_ge_submit_metadata(22u, 0x1000u);
    stream_request.args[1] =
        (uint32_t)(sizeof(stream_list) / sizeof(stream_list[0]));
    stream_request.args[2] = 2u | 0x10000u;
    CHECK(vitamips_arm_ge_handle(&stream_service, &stream_request,
                                 &response) == 0);
    CHECK((int32_t)response == VITAMIPS_GE_DECODE_OK);
    CHECK(cdram.draws == 2u && cdram.resumes == 1u && cdram.ends == 1u);
    CHECK(stream_service.continuation_count == 1u);
    CHECK(stream_service.contexts[1].active == 0u);
    CHECK(events->signal_count == 0u && events->saw_finish == 1u &&
          events->finish_id == 0x88u);
    CHECK(stream_service.last_primitive_count == 2u);
  }

  {
    uint32_t mask;
    for (mask = 0u; mask < 256u; mask++) {
      uint32_t alpha;
      vitamips_ge_alpha_mask_weights((uint8_t)mask, alpha_weights);
      CHECK(vitamips_ge_alpha_mask_reference(0xa5u, (uint8_t)mask) ==
            (uint8_t)(0xa5u & mask));
      for (alpha = 0u; alpha < 256u; alpha++) {
        float reconstructed = 0.0f;
        uint32_t bit;
        for (bit = 0u; bit < 8u; bit++)
          if ((alpha & (1u << bit)) != 0u)
            reconstructed += alpha_weights[bit];
        CHECK((uint32_t)reconstructed == (alpha & mask));
      }
    }
  }

  /* Unsupported-command telemetry: unknown opcodes are recorded in the
     mask/word count, true no-ops (NOP, TEXSYNC) are not, skipped
     draw-class commands are counted apart, and the live taints follow
     their argument — persisting across list boundaries like the rest of
     the PSP state, with ORIGIN sticky. */
  {
    VitaMipsGeState state;
    DrawCapture capture;
    static const uint32_t unsupported_list[] = {
      0x00000000u, /* NOP: not recorded */
      0xcc000000u, /* TEXSYNC: not recorded */
      0x03000000u, /* no such command: recorded */
      0x0c000000u  /* END */
    };
    static const uint32_t raster_list[] = {
      0x27000001u, /* colour test enable */
      0xd8000003u, /* NOTEQUAL */
      0xd9123456u, /* reference */
      0xda00ff00u, /* mask */
      0x28000001u, /* logic enable */
      0xe6000006u, /* XOR */
      0xe8ff0000u, /* pixel mask */
      0xca112233u, /* texture env colour */
      0x20000001u, /* dither enable */
      0xe2004321u, /* dither row 0 */
      0xc9010100u, /* texture function: doubling, RGBA, modulate */
      0x0c000000u
    };
    memset(&capture, 0, sizeof(capture));
    vitamips_ge_state_init(&state);
    CHECK(vitamips_ge_decode(&state, unsupported_list,
                             sizeof(unsupported_list) / 4u, capture_draw,
                             &capture) == VITAMIPS_GE_DECODE_OK);
    CHECK(state.unsupported_words == 1u);
    CHECK((state.unsupported_mask[0x03u >> 5] &
           (1u << (0x03u & 31u))) != 0u);
    CHECK((state.unsupported_mask[0] & 1u) == 0u);
    CHECK((state.unsupported_mask[0xccu >> 5] &
           (1u << (0xccu & 31u))) == 0u);
    vitamips_ge_state_begin_list(&state);
    CHECK(state.unsupported_words == 1u);
    CHECK(vitamips_ge_decode(&state, raster_list, sizeof(raster_list) / 4u,
                             capture_draw, &capture) ==
          VITAMIPS_GE_DECODE_OK);
    CHECK(state.unsupported_words == 1u);
    CHECK(state.raster.color_test_enabled && state.raster.color_func == 3u &&
          state.raster.color_ref == 0x123456u &&
          state.raster.color_mask == 0x00ff00u);
    CHECK(state.raster.logic_enabled && state.raster.logic_op == 6u);
    CHECK(state.raster.mask_rgb == 0xff0000u);
    CHECK(state.raster.texture_env == 0x112233u);
    CHECK(state.raster.dither_enabled &&
          state.raster.dither_rows[0] == 0x4321u);
    CHECK(state.texture.color_doubling && state.texture.component);
  }

  /* Each decoder hand-off: curves, transfers, CLOAD, immediates, bbox. */
  {
    static const uint32_t work_list[] = {
      0x36000204u, /* patch division u=4 v=2 */
      0x05000404u, /* BEZIER 4x4 */
      0x06140507u, /* SPLINE 7x5 with edge types u=0 v=... */
      0xb2001000u, 0xb3080200u, 0xb4002000u, 0xb5090400u,
      0xeb000401u, 0xec000802u, 0xee001c0fu,
      0xea000001u, /* TRANSFER 32-bit */
      0xc4000008u, /* CLOAD 8 blocks */
      0x07000008u, /* BBOX: the backend says outside */
      0x09000000u, /* BJUMP taken to word 0 of nothing is checked below */
      0x0c000000u
    };
    static const uint32_t imm_list[] = {
      0x12800000u, /* through mode, for the immediate origin */
      0xf0008100u, 0xf1008200u, 0xf2001234u, 0xf6112233u, 0xf7000344u,
      0xf0008200u, 0xf7000744u, /* keep primitive, second vertex */
      0xf0008300u, 0xf7000744u,
      0xf0008400u, 0xf7000644u, /* primitive changes: first three flush */
      0x0c000000u
    };
    VitaMipsGeState work_state;
    memset(&capture, 0, sizeof(capture));
    vitamips_ge_state_init(&work_state);
    CHECK(work_state.patch.division_u == 1u);
    /* Without a resolver the taken BJUMP has nowhere to go: that proves it was
       taken, since a visible box would have fallen through to END. */
    CHECK(vitamips_ge_decode(&work_state, work_list,
                             sizeof(work_list) / 4u, reject_draw, 0) ==
          VITAMIPS_GE_DECODE_BAD_FLOW_TARGET);
    CHECK(work_state.patch.division_u == 4u &&
          work_state.patch.division_v == 2u);
    CHECK(work_state.transfer.src == 0x001000u &&
          work_state.transfer.dst_width == 0x090400u &&
          work_state.transfer.size == 0x001c0fu);
    CHECK(work_state.texture.clut_blocks == 8u);
    CHECK(work_state.bbox_result == 0u);
    CHECK(work_state.unsupported_words == 0u);
    vitamips_ge_state_init(&work_state);
    CHECK(vitamips_ge_decode(&work_state, imm_list, sizeof(imm_list) / 4u,
                             capture_draw, &capture) ==
          VITAMIPS_GE_DECODE_OK);
    CHECK(work_state.immediate.count == 0u);
    /* The primitive change flushed three, then END flushed the fourth. */
    CHECK(work_state.immediate_vertices[0].x == 64.0f);
    CHECK(work_state.immediate_vertices[0].y == 32.0f);
    CHECK(work_state.immediate_vertices[0].color == 0x44112233u);
  }

  /* A saved context rebuilds both decoded registers and matrices. */
  {
    static uint32_t saved[VITAMIPS_GE_CONTEXT_WORDS];
    VitaMipsGeState context_state;
    float matrix[16];
    static const uint32_t context_list[] = {
      0x1d000001u, /* cull on */
      0xde000004u, /* depth func */
      0x2a000000u, 0x2b3f8000u, /* bone 0, first element 1.0 */
      0x0f000000u, /* FINISH must not come back */
      0x0c000000u
    };
    _Static_assert(256u + VITAMIPS_GE_CONTEXT_MATRIX_WORDS <=
                       VITAMIPS_GE_CONTEXT_WORDS, "context fits PspGeContext");
    vitamips_ge_state_init(&context_state);
    CHECK(vitamips_ge_decode(&context_state, context_list,
                             sizeof(context_list) / 4u, 0, 0) ==
          VITAMIPS_GE_DECODE_OK);
    context_state.view_matrix[3] = 7.0f;
    vitamips_ge_state_save(&context_state, saved);
    vitamips_ge_state_init(&context_state);
    CHECK(!context_state.raster.cull_enabled);
    vitamips_ge_state_restore(&context_state, saved);
    CHECK(context_state.raster.cull_enabled &&
          context_state.raster.depth_func == 4u);
    CHECK(context_state.view_matrix[3] == 7.0f);
    CHECK(vitamips_ge_state_matrix(&context_state, 9u, matrix) == 12u &&
          matrix[3] == 7.0f);
    CHECK(vitamips_ge_state_matrix(&context_state, 10u, matrix) == 16u);
    CHECK(vitamips_ge_state_matrix(&context_state, 12u, matrix) == 0u);
    CHECK(vitamips_ge_state_matrix(&context_state, 0u, matrix) == 12u &&
          matrix[0] == 1.0f);
  }

  /* The driver's software stack: SIGNAL CALL/RET, nested past the two hardware
     levels, restoring OFFSET and landing back after the pair. */
  {
    static uint32_t flow[64];
    VitaMipsGeState flow_state;
    VitaMipsGeExec exec;
    uint32_t base = 0x08100000u;
    memset(flow, 0, sizeof(flow));
    /* 0: SIGNAL CALL -> word 8; 2: END */
    flow[0] = 0x0e000000u | (0x11u << 16) | (base >> 16);
    flow[1] = 0x0c000000u | ((base + 8u * 4u) & 0xffffu);
    flow[2] = 0x0f000077u;
    flow[3] = 0x0c000000u;
    /* 8: OFFSET change; SIGNAL RET */
    flow[8] = 0x13000500u;
    flow[9] = 0x0e000000u | (0x12u << 16);
    flow[10] = 0x0c000000u;
    vitamips_ge_state_init(&flow_state);
    vitamips_ge_state_begin_list(&flow_state);
    flow_state.list_address = base;
    memset(&exec, 0, sizeof(exec));
    CHECK(vitamips_ge_decode_exec(&flow_state, flow, 64u, 0, 0, &exec) ==
          VITAMIPS_GE_DECODE_OK);
    CHECK(flow_state.saw_finish && flow_state.finish_id == 0x77u);
    CHECK(flow_state.offset == 0u && flow_state.soft_depth == 0u);
    flow[0] = 0x0e000000u | (0x12u << 16);
    flow[1] = 0x0c000000u;
    vitamips_ge_state_begin_list(&flow_state);
    flow_state.list_address = base;
    CHECK(vitamips_ge_decode_exec(&flow_state, flow, 64u, 0, 0, &exec) ==
          VITAMIPS_GE_DECODE_SOFT_STACK);
  }

  puts("ok: PSP GE alpha/stencil state, stall and draw events");
  return 0;
}
