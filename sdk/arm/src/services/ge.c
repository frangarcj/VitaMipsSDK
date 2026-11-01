#include <vitamips/arm/services/ge.h>
#include <vitamips/rpc_contract.h>

#include <string.h>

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
  if (!service || !word_limit || (physical & 3u) != 0u ||
      !vitamips_guest_ram_offset(physical, 4u, &offset))
    return 0;
  words = vitamips_guest_ram_span(offset) / 4u;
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
  block->gpu_fence = service->last_fence ?
      service->last_fence(service->backend_context) : 0u;
  for (index = 0; index < VITAMIPS_GE_MAX_SIGNALS; index++)
    block->signals[index] =
        index < count ? service->state.signal_events[index] : 0u;
  if (service->writeback)
    service->writeback(service->backend_context, block,
                       (uint32_t)sizeof(*block));
}

static uint64_t handle_query(VitaMipsArmGeService *service, uint32_t query,
                             uint32_t address)
{
  VitaMipsGeState *state = &service->state;
  uint32_t operation = query & 0xffu;
  uint32_t operand = query >> 8;
  uint32_t offset;
  uint32_t size = 0u;
  void *buffer = 0;
  uint32_t scratch[VITAMIPS_GE_CONTEXT_WORDS];
  if (!service->state_initialized) {
    vitamips_ge_state_init(state);
    service->state_initialized = 1u;
  }
  if (operation == VITAMIPS_GE_QUERY_GET_COMMAND)
    return make_response(VITAMIPS_GE_DECODE_OK,
                         operand < 256u ? state->command[operand] : 0u);
  if (operation == VITAMIPS_GE_QUERY_SAVE_CONTEXT ||
      operation == VITAMIPS_GE_QUERY_RESTORE_CONTEXT)
    size = VITAMIPS_GE_CONTEXT_WORDS * 4u;
  else if (operation == VITAMIPS_GE_QUERY_GET_MATRIX)
    size = 16u * 4u;
  else if (operation == VITAMIPS_GE_QUERY_GET_STACK)
    size = 8u * 4u;
  if (size == 0u)
    return make_response(VITAMIPS_GE_DECODE_INVALID, 0u);
  if (address != 0u) {
    /* The buffer travels as an offset from the base of guest RAM. */
    if (!vitamips_guest_ram_offset(VITAMIPS_CDRAM_PSP_BASE + address, size, &offset))
      return make_response(VITAMIPS_GE_DECODE_INVALID, 0u);
    buffer = service->map_offset(service->backend_context, offset, size);
    if (!buffer)
      return make_response(VITAMIPS_GE_DECODE_INVALID, 0u);
  } else if (operation != VITAMIPS_GE_QUERY_GET_STACK) {
    return make_response(VITAMIPS_GE_DECODE_INVALID, 0u);
  }
  if (operation == VITAMIPS_GE_QUERY_RESTORE_CONTEXT) {
    if (service->invalidate)
      service->invalidate(service->backend_context, buffer, size);
    memcpy(scratch, buffer, size);
    vitamips_ge_state_restore(state, scratch);
    return make_response(VITAMIPS_GE_DECODE_OK, 0u);
  }
  if (operation == VITAMIPS_GE_QUERY_SAVE_CONTEXT) {
    memset(scratch, 0, sizeof(scratch));
    vitamips_ge_state_save(state, scratch);
    memcpy(buffer, scratch, size);
  } else if (operation == VITAMIPS_GE_QUERY_GET_MATRIX) {
    uint32_t count = vitamips_ge_state_matrix(state, operand, (float *)buffer);
    if (count == 0u)
      return make_response(VITAMIPS_GE_DECODE_INVALID, 0u);
  } else if (buffer) {
    /* The frame operand counts from the innermost call, as Sony's does. */
    uint32_t *out = buffer;
    memset(out, 0, size);
    if (operand < state->soft_depth) {
      const VitaMipsGeSoftFrame *frame =
          &state->soft_stack[state->soft_depth - 1u - operand];
      out[0] = frame->return_address;
      out[1] = frame->offset;
      out[2] = frame->base;
    }
  }
  if (buffer && service->writeback)
    service->writeback(service->backend_context, buffer, size);
  return make_response(VITAMIPS_GE_DECODE_OK,
                       operation == VITAMIPS_GE_QUERY_GET_STACK ?
                           state->soft_depth : 0u);
}

int vitamips_arm_ge_handle(void *context,
                           const VitaMipsKermitRequest *request,
                           uint64_t *response)
{
  VitaMipsArmGeService *service = context;
  VitaMipsArmGeListContext *list_context;
  uint32_t offset;
  uint32_t word_count;
  uint32_t queue_word;
  uint32_t queue_id;
  uint32_t continuation;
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
  queue_word = (uint32_t)request->args[2];
  queue_id = queue_word & 0xffffu;
  continuation = (queue_word >> 16) & 1u;
  if ((queue_word & VITAMIPS_GE_SUBMIT_QUERY) != 0u) {
    if (word_count == 0u && !continuation)
      *response = handle_query(service, (uint32_t)request->args[3], offset);
    return 0;
  }
  if ((queue_word & VITAMIPS_GE_SUBMIT_GPU_WAIT) != 0u) {
    if (word_count != 0u || continuation)
      return 0;
    if (service->wait_idle &&
        service->wait_idle(service->backend_context) < 0)
      *response = make_response(VITAMIPS_GE_DECODE_DRAW_FAILED, 0);
    else
      *response = make_response(VITAMIPS_GE_DECODE_OK, 0);
    return 0;
  }
  if ((offset & 3u) != 0u || word_count == 0u ||
      word_count > VITAMIPS_GE_MAX_LIST_WORDS)
    return 0;
  size = word_count * (uint32_t)sizeof(*words);
  {
    uint32_t checked;
    if (offset > VITAMIPS_GUEST_RAM_SIZE ||
        !vitamips_guest_ram_offset(VITAMIPS_CDRAM_PSP_BASE + offset, size,
                                   &checked))
      return 0;
  }
  list_context =
      queue_id >= 1u && queue_id <= VITAMIPS_ARM_GE_MAX_CONTEXTS ?
      &service->contexts[queue_id - 1u] : 0;
  /* A continuation must match the stalled list it claims to resume. */
  if (continuation &&
      (!list_context || !list_context->active ||
       list_context->list_offset != offset))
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
  if (continuation) {
    vitamips_ge_state_begin_segment(&service->state);
    service->continuation_count++;
  } else {
    vitamips_ge_state_begin_list(&service->state);
    if (list_context)
      list_context->active = 0;
  }
  service->state.list_address = VITAMIPS_CDRAM_PSP_BASE + offset;
  {
    VitaMipsArmGeListBoundary open = continuation && service->resume_list ?
        service->resume_list : service->begin_list;
    if (open && open(service->backend_context) < 0) {
      result = VITAMIPS_GE_DECODE_DRAW_FAILED;
      if (list_context)
        list_context->active = 0;
    } else {
      VitaMipsGeExec exec;
      memset(&exec, 0, sizeof(exec));
      exec.resolve = service_resolve;
      exec.resolve_context = service;
      exec.resume_pc = continuation ? list_context->resume_pc : 0u;
      /* Only resumable clients can honor the SUSPEND handler ordering. */
      exec.break_on_suspend = list_context != 0;
      result = vitamips_ge_decode_exec(&service->state, words, word_count,
                                       service->draw,
                                       service->backend_context, &exec);
      if ((result == VITAMIPS_GE_DECODE_STALLED ||
           result == VITAMIPS_GE_DECODE_SUSPENDED) && list_context) {
        /* Keep the scene and per-list resources alive across the stall. */
        VitaMipsArmGeListBoundary suspend = service->suspend_list ?
            service->suspend_list : service->end_list;
        if (suspend && suspend(service->backend_context) < 0) {
          result = VITAMIPS_GE_DECODE_DRAW_FAILED;
          list_context->active = 0;
        } else {
          list_context->active = 1;
          list_context->list_offset = offset;
          list_context->resume_pc = service->state.stall_pc;
        }
      } else {
        int end_result = service->end_list ?
            service->end_list(service->backend_context) : 0;
        if (result == VITAMIPS_GE_DECODE_OK && end_result < 0)
          result = VITAMIPS_GE_DECODE_DRAW_FAILED;
        if (list_context)
          list_context->active = 0;
      }
    }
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
