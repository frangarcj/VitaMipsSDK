#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vitamips/rpc_contract.h>
#include <vitamips/mips/kermit_hw.h>
#include "kermit_protocol_reference.h"

#define MODEL_MODES 16u
#define MODEL_QUEUE_CAPACITY 16u
#define MODEL_CHANNELS 3u

static unsigned g_checks;

#define CHECK(expr) do {                                                     \
  g_checks++;                                                               \
  if (!(expr)) {                                                            \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);         \
    exit(1);                                                                \
  }                                                                         \
} while (0)

typedef struct ModelQueue {
  uint32_t request[MODEL_QUEUE_CAPACITY];
  unsigned read_index;
  unsigned write_index;
  unsigned count;
  int pending;
  uint32_t pending_request;
} ModelQueue;

typedef struct SceCompatModel {
  ModelQueue mode[MODEL_MODES];
  uint64_t response[MODEL_CHANNELS];
  unsigned response_ready[MODEL_CHANNELS];
} SceCompatModel;

static int model_irq_enqueue(SceCompatModel *model, unsigned mode,
                             uint32_t request)
{
  ModelQueue *queue;
  if (mode >= MODEL_MODES)
    return -1;
  queue = &model->mode[mode];
  if (queue->count == MODEL_QUEUE_CAPACITY) {
    if (queue->pending)
      return -2;
    queue->pending = 1;
    queue->pending_request = request;
    return 1;
  }
  queue->request[queue->write_index] = request;
  queue->write_index = (queue->write_index + 1u) & 15u;
  queue->count++;
  return 0;
}

static int model_wait_request(SceCompatModel *model, unsigned mode,
                              unsigned channel, uint32_t *request)
{
  ModelQueue *queue;
  if (mode >= MODEL_MODES || channel >= MODEL_CHANNELS)
    return -1;
  queue = &model->mode[mode];
  if (queue->count == 0u)
    return -2;
  *request = queue->request[queue->read_index];
  queue->read_index = (queue->read_index + 1u) & 15u;
  queue->count--;
  if (queue->pending) {
    queue->request[queue->write_index] = queue->pending_request;
    queue->write_index = (queue->write_index + 1u) & 15u;
    queue->count++;
    queue->pending = 0;
  }
  return 0;
}

static int model_return_value(SceCompatModel *model, unsigned channel,
                              uint64_t value)
{
  if (channel >= MODEL_CHANNELS)
    return -1;
  model->response[channel] = value;
  model->response_ready[channel]++;
  return 0;
}

static void test_wire_layout(void)
{
  CHECK(sizeof(VitaMipsKermitRequest) == 0x80u);
  CHECK(offsetof(VitaMipsKermitRequest, command) == 0x00u);
  CHECK(offsetof(VitaMipsKermitRequest, semaphore_id) == 0x04u);
  CHECK(offsetof(VitaMipsKermitRequest, response_addr) == 0x08u);
  CHECK(offsetof(VitaMipsKermitRequest, args) == 0x10u);
  CHECK(sizeof(VitaMipsKermitReturnParam) == 0x08u);
  CHECK(offsetof(VitaMipsKermitReturnParam, semaphore_id) == 0x00u);
  CHECK(offsetof(VitaMipsKermitReturnParam, response_addr) == 0x04u);
  CHECK(sizeof(VitaMipsExtraDraw) == 0x40u);
  CHECK(offsetof(VitaMipsExtraDraw, coords) == 0x10u);
  CHECK(sizeof(VitaMipsKermitTrace) == 0x40u);
  CHECK(VITAMIPS_KERMIT_TRACE_ADDR >=
        VITAMIPS_REQUEST_BASE +
        VITAMIPS_NUM_CHANNELS * VITAMIPS_REQUEST_STRIDE);
  CHECK((VITAMIPS_KERMIT_TRACE_ADDR & 0x3fu) == 0u);
  CHECK(sizeof(VitaMipsShared) <= 0x100u);
  CHECK(sizeof(VitaMipsShared) == 0x100u);
  CHECK(offsetof(VitaMipsShared, log) + sizeof(VitaMipsLogRing) <= 0x100u);
  CHECK(offsetof(VitaMipsShared, exception_count) == 0xfcu);
  CHECK(vitamips_exception_code(0u) == 0u);
  CHECK(vitamips_exception_code(4u << 2) == 4u);
  CHECK(vitamips_exception_code(5u << 2) == 5u);

  CHECK(sizeof(SceKermitRequest) == 0x80u);
  CHECK(sizeof(SceKermitReturnParam) == 0x08u);
  CHECK(sizeof(VitaMipsKermitReturnParam) == sizeof(SceKermitReturnParam));
  CHECK(sizeof(SceKermitCommandSlot) == 0x08u);
  CHECK(sizeof(SceKermitResponseSlot) == 0x20u);
  CHECK(offsetof(SceCompatSharedSram, command) == 0x800u);
  CHECK(offsetof(SceCompatSharedSram, response) == 0x840u);
  CHECK(offsetof(SceCompatSharedSram, interrupt) == 0x8c0u);
  CHECK(sizeof(SceCompatSharedSram) == 0x1000u);
}

static void test_mode_routing(void)
{
  static const int channel_modes[VITAMIPS_NUM_CHANNELS] =
      VITAMIPS_CHANNEL_MODES;
  unsigned mode;
  CHECK(channel_modes[0] == 15);
  CHECK(channel_modes[1] == 5);
  CHECK(channel_modes[2] == 6);
  CHECK((VITAMIPS_REQUEST_BASE & 0x3fu) == 0u);
  CHECK((VITAMIPS_REQUEST_STRIDE & 0x3fu) == 0u);
  for (mode = 0; mode < MODEL_MODES; mode++) {
    unsigned expected = mode == 5u ? 1u : mode == 6u ? 2u : 0u;
    CHECK(vitamips_channel_for_mode(mode) == expected);
  }
  CHECK(vitamips_channel_for_mode(14u) == 0u);
  CHECK(vitamips_channel_for_mode(15u) == 0u);
}

static void test_reversed_interrupt_contract(void)
{
  volatile uint32_t response_armed = 1u;
  unsigned channel;
  CHECK(VITAMIPS_INTC_ENABLE0_ADDR == 0xbc300008u);
  CHECK(VITAMIPS_INTC_SYSTEM_ENABLE0 == 0x2000000fu);
  CHECK(VITAMIPS_INTC_KERMIT_INTERRUPT == 31u);
  CHECK(VITAMIPS_INTC_KERMIT_REQUIRED == 0xa000000fu);
  for (channel = 0; channel < MODEL_CHANNELS; channel++) {
    CHECK(vitamips_kermit_request_bit(channel) == (1u << (channel + 4u)));
    CHECK(vitamips_kermit_response_bit(channel) == (1u << (channel + 7u)));
  }
  CHECK(vitamips_kermit_request_bit(MODEL_CHANNELS) == 0u);
  CHECK(vitamips_kermit_response_bit(MODEL_CHANNELS) == 0u);
  CHECK(vitamips_kermit_claim_response(&response_armed));
  CHECK(response_armed == 0u);
  CHECK(!vitamips_kermit_claim_response(&response_armed));
  response_armed = 1u;
  CHECK(vitamips_kermit_claim_response(&response_armed));
  CHECK(!vitamips_kermit_claim_response(0));
}

static void test_commands_and_sequences(void)
{
  VitaMipsKermitRequest request;
  memset(&request, 0, sizeof(request));

  CHECK(vitamips_command_supported(VITAMIPS_RPC_PING));
  CHECK(VITAMIPS_RPC_PING_REPLY == 0x564d49505350494eull);
  CHECK(vitamips_command_supported(VITAMIPS_RPC_DRAW_GXM));
  CHECK(vitamips_command_supported(VITAMIPS_RPC_DRAW_LIST));
  CHECK(vitamips_command_supported(VITAMIPS_RPC_AUDIO_PROBE));
  CHECK(vitamips_command_supported(VITAMIPS_RPC_ME_EXEC));
  CHECK(vitamips_command_supported(VITAMIPS_RPC_EXTRA_DRAW));
  CHECK(vitamips_request_is_sequenced(VITAMIPS_RPC_EXTRA_DRAW));
  CHECK(!vitamips_request_is_sequenced(VITAMIPS_RPC_AUDIO_PROBE));
  CHECK(!vitamips_request_is_sequenced(VITAMIPS_RPC_ME_EXEC));
  CHECK(!vitamips_command_supported(0u));
  CHECK(!vitamips_command_supported(0xdeadu));

  request.command = VITAMIPS_RPC_EXTRA_DRAW;
  request.args[0] = ((uint64_t)0x12345678u << 32) | 0xaabbccddu;
  CHECK(vitamips_request_sequence(&request) == 0x12345678u);
  request.command = VITAMIPS_RPC_AUDIO_PROBE;
  request.args[3] = 0x33445566u;
  CHECK(vitamips_request_sequence(&request) == 0x33445566u);
  request.command = VITAMIPS_RPC_ME_EXEC;
  request.args[6] = 0x778899aau;
  CHECK(vitamips_request_sequence(&request) == 0x778899aau);
}

static void test_address_helpers(void)
{
  uint32_t offset = 0xffffffffu;
  int token;

  token = (int)((VITAMIPS_CDRAM_PSP_BASE + 0x100u) >> 1);
  CHECK(vitamips_request_token_offset(token, &offset));
  CHECK(offset == 0x100u);
  token = (int)((VITAMIPS_CDRAM_PSP_BASE - 2u) >> 1);
  CHECK(!vitamips_request_token_offset(token, &offset));
  token = (int)((VITAMIPS_CDRAM_PSP_BASE + VITAMIPS_CDRAM_SIZE) >> 1);
  CHECK(!vitamips_request_token_offset(token, &offset));

  CHECK(vitamips_mips_cdram_offset(0xa8000180u, 0x40u, &offset));
  CHECK(offset == 0x180u);
  CHECK(vitamips_mips_cdram_offset(0x087fffffu, 1u, &offset));
  CHECK(offset == VITAMIPS_CDRAM_SIZE - 1u);
  CHECK(!vitamips_mips_cdram_offset(0x087fffffu, 2u, &offset));
  CHECK(vitamips_mips_cdram_offset(0x08800000u, 0u, &offset));
  CHECK(offset == VITAMIPS_CDRAM_SIZE);
  CHECK(!vitamips_mips_cdram_offset(0x08800001u, 0u, &offset));

  CHECK(vitamips_guest_ram_offset(0x88800000u, 16u, &offset));
  CHECK(offset == 0x00800000u);
  CHECK(vitamips_guest_ram_offset(0x09fffff0u, 16u, &offset));
  CHECK(!vitamips_guest_ram_offset(0x09fffff0u, 17u, &offset));
  CHECK(!vitamips_guest_ram_offset(0x0a000000u, 4u, &offset));
  CHECK(!vitamips_guest_ram_offset(0x0affffffu, 1u, &offset));
  CHECK(vitamips_guest_ram_offset(0x0b000000u, 4u, &offset));
  CHECK(offset == 0x03000000u);
  CHECK(!vitamips_guest_ram_offset(0x09000000u, 0x02000000u, &offset));
  CHECK(vitamips_guest_ram_offset(0x0bfffffcu, 4u, &offset));
  CHECK(!vitamips_guest_ram_offset(0x0bfffffcu, 5u, &offset));
  CHECK(!vitamips_guest_ram_offset(0x0c000000u, 1u, &offset));
  /* The GE's eDRAM window and its mirrors reach the emulated eDRAM; below it is nothing. */
  CHECK(vitamips_guest_ram_offset(0x04600010u, 4u, &offset));
  CHECK(offset == VITAMIPS_GE_EDRAM_PSP_ADDR - VITAMIPS_CDRAM_PSP_BASE + 0x10u);
  CHECK(!vitamips_guest_ram_offset(0x03fffffcu, 4u, &offset));
  CHECK(!vitamips_guest_ram_offset(0x04800000u, 4u, &offset));
  CHECK(vitamips_guest_ram_span(0x01fffff0u) == 16u);
  CHECK(vitamips_guest_ram_span(0x03ffffffu) == 1u);
  CHECK(vitamips_cdram_range_valid(0u, VITAMIPS_CDRAM_SIZE));
  CHECK(vitamips_cdram_range_valid(VITAMIPS_CDRAM_SIZE, 0u));
  CHECK(!vitamips_cdram_range_valid(1u, VITAMIPS_CDRAM_SIZE));
  CHECK(!vitamips_cdram_range_valid(0xffffffffu, 2u));
}

static void test_range_properties(void)
{
  uint32_t state = 0x9e3779b9u;
  unsigned i;
  for (i = 0; i < 100000u; i++) {
    uint32_t offset;
    uint32_t size;
    int expected;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    offset = state;
    state = state * 1664525u + 1013904223u;
    size = state;
    expected = (uint64_t)offset + (uint64_t)size <= VITAMIPS_CDRAM_SIZE;
    CHECK(vitamips_cdram_range_valid(offset, size) == expected);
  }
}

static VitaMipsExtraDraw valid_draw(uint32_t sequence)
{
  VitaMipsExtraDraw draw;
  memset(&draw, 0, sizeof(draw));
  draw.magic = VITAMIPS_EXTRA_MAGIC;
  draw.version = VITAMIPS_EXTRA_VERSION;
  draw.size = sizeof(draw);
  draw.sequence = sequence;
  draw.color = 0xff336699u;
  return draw;
}

static void test_extra_contract(void)
{
  VitaMipsExtraDraw draw = valid_draw(42u);
  VitaMipsExtraDraw broken;
  uint64_t metadata = vitamips_extra_metadata(0x180u, sizeof(draw));
  CHECK((uint32_t)metadata == 0x180u);
  CHECK((uint32_t)(metadata >> 32) == sizeof(draw));
  CHECK(vitamips_validate_extra(&draw, 0x180u, sizeof(draw), 42u) ==
        VITAMIPS_EXTRA_VALID);
  CHECK(vitamips_validate_extra(&draw, VITAMIPS_CDRAM_SIZE - 1u,
                                sizeof(draw), 42u) ==
        VITAMIPS_EXTRA_BAD_RANGE);
  CHECK(vitamips_validate_extra(&draw, 0x180u, sizeof(draw) - 1u, 42u) ==
        VITAMIPS_EXTRA_BAD_WIRE_SIZE);
  broken = draw;
  broken.magic ^= 1u;
  CHECK(vitamips_validate_extra(&broken, 0x180u, sizeof(broken), 42u) ==
        VITAMIPS_EXTRA_BAD_MAGIC);
  broken = draw;
  broken.version++;
  CHECK(vitamips_validate_extra(&broken, 0x180u, sizeof(broken), 42u) ==
        VITAMIPS_EXTRA_BAD_VERSION);
  broken = draw;
  broken.size--;
  CHECK(vitamips_validate_extra(&broken, 0x180u, sizeof(broken), 42u) ==
        VITAMIPS_EXTRA_BAD_PACKET_SIZE);
  CHECK(vitamips_validate_extra(&draw, 0x180u, sizeof(draw), 43u) ==
        VITAMIPS_EXTRA_BAD_SEQUENCE);
}

static void test_all_mode_queues(void)
{
  SceCompatModel model;
  unsigned mode;
  memset(&model, 0, sizeof(model));
  for (mode = 0; mode < MODEL_MODES; mode++)
    CHECK(model_irq_enqueue(&model, mode, 0x1000u + mode) == 0);
  for (mode = MODEL_MODES; mode-- > 0u;) {
    uint32_t request = 0;
    CHECK(model_wait_request(&model, mode,
                             vitamips_channel_for_mode(mode), &request) == 0);
    CHECK(request == 0x1000u + mode);
  }
  CHECK(model_irq_enqueue(&model, 16u, 1u) < 0);
  CHECK(model_wait_request(&model, 0u, 3u, &(uint32_t){0}) < 0);
}

static void test_queue_wrap_and_backpressure(void)
{
  SceCompatModel model;
  uint32_t request;
  unsigned i;
  memset(&model, 0, sizeof(model));

  for (i = 0; i < MODEL_QUEUE_CAPACITY; i++)
    CHECK(model_irq_enqueue(&model, 15u, i + 1u) == 0);
  CHECK(model_irq_enqueue(&model, 15u, 17u) == 1);
  CHECK(model.mode[15].count == 16u);
  CHECK(model.mode[15].pending);
  CHECK(model_irq_enqueue(&model, 15u, 18u) == -2);
  for (i = 0; i < 17u; i++) {
    CHECK(model_wait_request(&model, 15u, 0u, &request) == 0);
    CHECK(request == i + 1u);
  }
  CHECK(model.mode[15].count == 0u);
  CHECK(!model.mode[15].pending);

  for (i = 0; i < 1000u; i++) {
    CHECK(model_irq_enqueue(&model, 14u, 0x80000000u + i) == 0);
    CHECK(model_wait_request(&model, 14u, 0u, &request) == 0);
    CHECK(request == 0x80000000u + i);
  }
}

static void test_offline_extra_roundtrip(void)
{
  SceCompatModel model;
  VitaMipsKermitRequest request;
  VitaMipsExtraDraw draw = valid_draw(7u);
  uint32_t request_address = VITAMIPS_CDRAM_PSP_BASE + 0x100u;
  uint32_t dequeued = 0;
  uint32_t offset = 0;
  uint64_t result = ((uint64_t)1u << 32);
  memset(&model, 0, sizeof(model));
  memset(&request, 0, sizeof(request));

  request.command = VITAMIPS_RPC_EXTRA_DRAW;
  request.args[0] = ((uint64_t)draw.sequence << 32) | draw.color;
  request.args[1] = vitamips_extra_metadata(0x180u, sizeof(draw));

  CHECK(model_irq_enqueue(&model, 15u, request_address) == 0);
  CHECK(model_wait_request(&model, 15u, 0u, &dequeued) == 0);
  CHECK(dequeued == request_address);
  CHECK(vitamips_request_token_offset((int)(dequeued >> 1), &offset));
  CHECK(offset == 0x100u);
  CHECK(vitamips_command_supported(request.command));
  CHECK(vitamips_request_sequence(&request) == draw.sequence);
  CHECK(vitamips_validate_extra(&draw, (uint32_t)request.args[1],
                                (uint32_t)(request.args[1] >> 32),
                                vitamips_request_sequence(&request)) ==
        VITAMIPS_EXTRA_VALID);
  CHECK(model_return_value(&model, 0u, result) == 0);
  CHECK(model.response_ready[0] == 1u);
  CHECK(model.response[0] == result);
  CHECK(model.response_ready[1] == 0u);
  CHECK(model.response_ready[2] == 0u);
  CHECK(model_return_value(&model, 3u, result) < 0);
}

int main(void)
{
  test_wire_layout();
  test_mode_routing();
  test_reversed_interrupt_contract();
  test_commands_and_sequences();
  test_address_helpers();
  test_range_properties();
  test_extra_contract();
  test_all_mode_queues();
  test_queue_wrap_and_backpressure();
  test_offline_extra_roundtrip();
  printf("ok: %u checks\n", g_checks);
  return 0;
}
