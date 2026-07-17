#include <vitamips/arm/services/ge.h>
#include <vitamips/rpc_contract.h>

/* Bounded window granted per flow-control resolution. The decoder
   re-resolves when a called list outlives the window, so the per-CALL
   invalidate cost stays proportional to what actually executes. */
#define VITAMIPS_GE_RESOLVE_WINDOW_WORDS 1024u

static uint64_t make_response(int result, uint32_t primitives)
{
  return ((uint64_t)primitives << 32) | (uint32_t)result;
}

static const uint32_t *service_resolve(void *context, uint32_t address,
                                       uint32_t *word_limit)
{
  VitaMipsArmGeService *service = context;
  uint32_t physical = address & 0x1fffffffu;
  uint32_t offset;
  uint32_t words;
  uint32_t *mapped;
  if (!service || !word_limit || physical < VITAMIPS_CDRAM_PSP_BASE)
    return 0;
  offset = physical - VITAMIPS_CDRAM_PSP_BASE;
  if ((offset & 3u) != 0u || !vitamips_cdram_range_valid(offset, 4u))
    return 0;
  words = (VITAMIPS_CDRAM_SIZE - offset) / 4u;
  if (words > VITAMIPS_GE_RESOLVE_WINDOW_WORDS)
    words = VITAMIPS_GE_RESOLVE_WINDOW_WORDS;
  mapped = service->map_offset(service->backend_context, offset,
                               words * (uint32_t)sizeof(*mapped));
  if (!mapped)
    return 0;
  if (service->invalidate)
    service->invalidate(service->backend_context, mapped,
                        words * (uint32_t)sizeof(*mapped));
  *word_limit = words;
  return mapped;
}

static void publish_events(VitaMipsArmGeService *service,
                           uint32_t event_offset)
{
  VitaMipsGeEventBlock *block;
  uint32_t index;
  uint32_t count = service->state.signal_count;
  if (event_offset == 0u || (event_offset & 3u) != 0u ||
      !vitamips_cdram_range_valid(event_offset,
                                  (uint32_t)sizeof(*block)))
    return;
  block = service->map_offset(service->backend_context, event_offset,
                              (uint32_t)sizeof(*block));
  if (!block)
    return;
  if (count > VITAMIPS_GE_MAX_SIGNALS)
    count = VITAMIPS_GE_MAX_SIGNALS;
  block->signal_count = count;
  block->finish_id = service->state.finish_id;
  block->saw_finish = service->state.saw_finish;
  block->reserved = 0;
  for (index = 0; index < VITAMIPS_GE_MAX_SIGNALS; index++)
    block->signals[index] =
        index < count ? service->state.signal_events[index] : 0u;
  if (service->writeback)
    service->writeback(service->backend_context, block,
                       (uint32_t)sizeof(*block));
}

int vitamips_arm_ge_handle(void *context,
                           const VitaMipsKermitRequest *request,
                           uint64_t *response)
{
  VitaMipsArmGeService *service = context;
  uint32_t offset;
  uint32_t word_count;
  uint32_t size;
  uint32_t *words;
  int result;

  if (!service || !request || !response || !service->map_offset)
    return -1;
  *response = make_response(VITAMIPS_GE_DECODE_INVALID, 0);
  if (request->command != VITAMIPS_GE_SUBMIT)
    return 0;
  offset = (uint32_t)request->args[0];
  word_count = (uint32_t)request->args[1];
  if ((offset & 3u) != 0u || word_count == 0u ||
      word_count > VITAMIPS_GE_MAX_LIST_WORDS)
    return 0;
  size = word_count * (uint32_t)sizeof(*words);
  if (!vitamips_cdram_range_valid(offset, size))
    return 0;
  words = service->map_offset(service->backend_context, offset, size);
  if (!words)
    return 0;
  if (service->invalidate)
    service->invalidate(service->backend_context, words, size);

  if (!service->state_initialized) {
    vitamips_ge_state_init(&service->state);
    service->state_initialized = 1u;
  }
  vitamips_ge_state_begin_list(&service->state);
  service->state.list_address = VITAMIPS_CDRAM_PSP_BASE + offset;
  if (service->begin_list &&
      service->begin_list(service->backend_context) < 0) {
    result = VITAMIPS_GE_DECODE_DRAW_FAILED;
  } else {
    VitaMipsGeExec exec;
    int end_result;
    exec.resolve = service_resolve;
    exec.resolve_context = service;
    result = vitamips_ge_decode_exec(&service->state, words, word_count,
                                     service->draw,
                                     service->backend_context, &exec);
    end_result = service->end_list ?
        service->end_list(service->backend_context) : 0;
    if (result == VITAMIPS_GE_DECODE_OK && end_result < 0)
      result = VITAMIPS_GE_DECODE_DRAW_FAILED;
  }
  publish_events(service, (uint32_t)request->args[3]);
  service->last_result = result;
  service->last_word_count = word_count;
  service->last_words_consumed = service->state.words_consumed;
  service->last_primitive_count = service->state.primitive_count;
  service->last_signal_count = service->state.signal_count;
  *response = make_response(result, service->state.primitive_count);
  return 0;
}
