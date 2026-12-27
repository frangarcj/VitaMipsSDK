#include <pspge.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/ge.h>
#include <vitamips/mips/cdram.h>
#include <vitamips/mips/module.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/mips/time.h>
#include <vitamips/rpc_contract.h>

#define VITAMIPS_GE_MAX_QUEUES 64
#define VITAMIPS_GE_MAX_CALLBACKS 8
/* What sceGeListSync reports for a paused list. pspge.h names this value CANCEL_DONE, which is
   what a queue's state means by it, so a paused queue keeps QUEUED and its paused flag. */
#define VITAMIPS_GE_LIST_PAUSED 4
/* Numerically SCE_ERROR_INVALID_MODE, which Sony's sceGeBreak returns. */
#define VITAMIPS_GE_ERROR_ARGUMENT      ((int)0x80000107u)
#define VITAMIPS_GE_ERROR_SIZE          ((int)0x80000104u)
#define VITAMIPS_GE_ERROR_ALREADY       ((int)0x80000020u)
#define VITAMIPS_GE_ERROR_BUSY          ((int)0x80000021u)
#define VITAMIPS_GE_ERROR_INVALID_VALUE ((int)0x800001feu)

typedef struct VitaMipsMipsGeQueue {
  const void *list;
  void *stall;
  int callback_id;
  int id;
  int state;
  int submitted;
  /* Incremental execution: a started list has an ARM-side context that
     resumes at its stall; sent_words is the stall grant already executed. */
  int started;
  /* sceGeBreak(0) pauses the active list; head-enqueued lists start paused
     until sceGeContinue, exactly like Sony's driver. */
  int paused;
  /* PspGeListArgs: the state around this list comes back when it completes. */
  PspGeContext *context;
  /* Fully decoded, but the GPU has not retired its last scene yet: the list
     reads as DRAWING and its finish callback waits, like Sony's interrupt. */
  int retire_pending;
  int has_finish;
  uint32_t finish_id;
  uint32_t gpu_fence;
  uint32_t retire_sequence;
  uint32_t sent_words;
  uint32_t order;
} VitaMipsMipsGeQueue;

static VitaMipsMipsGeQueue g_queues[VITAMIPS_GE_MAX_QUEUES];
static PspGeCallbackData g_callbacks[VITAMIPS_GE_MAX_CALLBACKS];

/* ARM writes SIGNAL/FINISH events here after each submit. The union keeps
   the block on exclusive cache lines: MIPS only ever touches it through the
   uncached alias, so no dirty neighbouring line can write back over it. */
static union {
  VitaMipsGeEventBlock block;
  uint8_t pad[128];
} g_events __attribute__((aligned(64)));

static uint32_t g_sequence;
static uint32_t g_direct_lists;
static uint32_t g_published_lists;
static uint32_t g_span_count;
/* A span reached the ARM decoder since the last GPU-idle wait. */
static int g_gpu_pending;
static uint32_t g_retire_sequence;
static uint32_t g_enqueue_order;
static int g_last_queue = -1;
static uint32_t g_enq_dup;
static uint32_t g_enq_noslot;
static int g_edram_translation = 0x400;
static VitaMipsCdramUserRegion g_ge_list_region;
static VitaMipsCdramUserRegion g_ge_bss_region;
static VitaMipsCdramUserRegion g_ge_edram_region;
extern uint8_t __vitamips_ge_bss_start[];
extern uint8_t __vitamips_ge_bss_end[];

/* Private staging storage: vitamips_kermit_request{,_begin}() copies this
   into channel 0's own stable slot, draining any prior owner first, so a
   concurrent MSFS/control request on the same channel can never alias
   bytes GE is still using. */
static VitaMipsKermitRequest g_request_storage;
static volatile VitaMipsKermitRequest *const g_request =
    (volatile VitaMipsKermitRequest *)&g_request_storage;

/* Capped bring-up diagnostic: a wedged queue freezes the display while the
   application keeps running, so shout the first few causes to the log. */
static void ge_diag(const char *what, const VitaMipsMipsGeQueue *queue,
                    int detail)
{
  static uint32_t logged;
  if (logged >= 12u)
    return;
  logged++;
  if (queue)
    printf("[ge] %s q=%d state=%d sub=%d started=%d sent=%u detail=%d\n",
           what, queue->id, queue->state, queue->submitted, queue->started,
           (unsigned)queue->sent_words, detail);
  else
    printf("[ge] %s detail=%d\n", what, detail);
}

static int span_drain(void);
static int ge_query(uint32_t query, const void *buffer, uint64_t *response);

static void ge_drain_hook(void)
{
  span_drain();
}

static int ge_module_start(void *context)
{
  uint32_t ge_bss =
      (uint32_t)(uintptr_t)__vitamips_ge_bss_start & 0x1fffffffu;
  uint32_t ge_bss_size =
      (uint32_t)(__vitamips_ge_bss_end - __vitamips_ge_bss_start);
  int result;
  vitamips_kermit_set_drain_hook(VITAMIPS_GE_CHANNEL, ge_drain_hook);
  (void)context;
  result = vitamips_cdram_user_region_acquire(
      VITAMIPS_GE_LIST_ARENA_ADDR, VITAMIPS_GE_LIST_ARENA_SIZE,
      &g_ge_list_region);
  /* PSP VRAM is user memory: applications write sceGeEdramGetAddr()
     through its KU0/KU1 aliases (SuperPSX clears it via |0x40000000), and
     a closed block hangs the store instead of faulting. */
  if (result >= 0)
    result = vitamips_cdram_user_region_acquire(
        VITAMIPS_GE_EDRAM_PSP_ADDR, VITAMIPS_GE_EDRAM_SIZE,
        &g_ge_edram_region);
  /* libpspgu writes lists through the KU1 alias of VITAMIPS_GE_VISIBLE
     statics, which needs USER protection like the list arena. */
  if (result >= 0 && ge_bss_size != 0u)
    result = vitamips_cdram_user_region_acquire(ge_bss, ge_bss_size,
                                                &g_ge_bss_region);
  return result;
}

static void ge_module_stop(void *context)
{
  (void)context;
  if (g_ge_bss_region.token != 0u)
    vitamips_cdram_user_region_release(&g_ge_bss_region);
  if (g_ge_edram_region.token != 0u)
    vitamips_cdram_user_region_release(&g_ge_edram_region);
  if (g_ge_list_region.token != 0u)
    vitamips_cdram_user_region_release(&g_ge_list_region);
}

VITAMIPS_DEFINE_MODULE(g_ge_module, "ge", 30,
                       ge_module_start, ge_module_stop, 0);

uint32_t vitamips_ge_direct_list_count(void) { return g_direct_lists; }
uint32_t vitamips_ge_published_list_count(void) { return g_published_lists; }
uint32_t vitamips_ge_span_count(void) { return g_span_count; }

static uint32_t physical_address(const void *address)
{
  return (uint32_t)(uintptr_t)address & 0x1fffffffu;
}

static const uint32_t *producer_list(const void *address)
{
  uint32_t value = vitamips_ge_mips_producer_alias(
      (uint32_t)(uintptr_t)address);
  return (const uint32_t *)(uintptr_t)value;
}

static int cdram_pointer(const void *address, uint32_t size, uint32_t *offset)
{
  return vitamips_mips_cdram_offset(physical_address(address), size, offset);
}

/* The producer reads a list directly, so it has to be memory this CPU can reach. */
static int list_pointer(const void *address, uint32_t size, uint32_t *offset)
{
  return physical_address(address) >= VITAMIPS_CDRAM_PSP_BASE &&
      vitamips_guest_ram_offset(physical_address(address), size, offset);
}

static void clear_request(void)
{
  volatile uint32_t *word = (volatile uint32_t *)g_request;
  uint32_t index;
  for (index = 0; index < sizeof(*g_request) / sizeof(*word); index++)
    word[index] = 0;
}

static VitaMipsMipsGeQueue *find_queue(int id)
{
  int index;
  for (index = 0; index < VITAMIPS_GE_MAX_QUEUES; index++)
    if (g_queues[index].id == id)
      return &g_queues[index];
  return 0;
}

static void signal_finish(const VitaMipsMipsGeQueue *queue,
                          uint32_t finish_id)
{
  PspGeCallbackData *callback;
  if (queue->callback_id < 0 ||
      queue->callback_id >= VITAMIPS_GE_MAX_CALLBACKS)
    return;
  callback = &g_callbacks[queue->callback_id];
  if (callback->finish_func)
    callback->finish_func((int)finish_id, callback->finish_arg);
}

/* Complete decoded lists whose fence the GPU has retired, oldest first, or
   all of them after a GPU wait. The flag clears before the callback runs, so
   a handler that re-enters the GE cannot deliver the same list twice. */
static void retire_lists(int all)
{
  uint32_t retired = *(volatile uint32_t *)VITAMIPS_GE_RETIRED_ADDR;
  for (;;) {
    VitaMipsMipsGeQueue *oldest = 0;
    int index;
    for (index = 0; index < VITAMIPS_GE_MAX_QUEUES; index++) {
      VitaMipsMipsGeQueue *candidate = &g_queues[index];
      if (candidate->retire_pending &&
          (!oldest ||
           (int32_t)(candidate->retire_sequence -
                     oldest->retire_sequence) < 0))
        oldest = candidate;
    }
    if (!oldest ||
        (!all && oldest->gpu_fence != 0u &&
         (int32_t)(retired - oldest->gpu_fence) < 0))
      return;
    oldest->retire_pending = 0;
    oldest->state = PSP_GE_LIST_DONE;
    if (oldest->context) {
      ge_query(VITAMIPS_GE_QUERY_RESTORE_CONTEXT, oldest->context, 0);
      oldest->context = 0;
    }
    if (oldest->has_finish)
      signal_finish(oldest, oldest->finish_id);
  }
}

static uint32_t find_finish_id(const uint32_t *words, uint32_t word_count)
{
  uint32_t index;
  for (index = 0; index < word_count; index++)
    if (words[index] >> 24 == VITAMIPS_GE_CMD_FINISH)
      return words[index] & 0xffffu;
  return 0;
}

static volatile VitaMipsGeEventBlock *events_uncached(void)
{
  return (volatile VitaMipsGeEventBlock *)(uintptr_t)
      (physical_address(&g_events.block) | 0xa0000000u);
}

/* Sony's interrupt handler passes the low 16 bits of the SIGNAL word to the
   registered signal handler, in list order. */
static void deliver_signals(const VitaMipsMipsGeQueue *queue,
                            volatile const VitaMipsGeEventBlock *events)
{
  PspGeCallbackData *callback;
  uint32_t index;
  uint32_t count = events->signal_count;
  if (queue->callback_id < 0 ||
      queue->callback_id >= VITAMIPS_GE_MAX_CALLBACKS)
    return;
  callback = &g_callbacks[queue->callback_id];
  if (!callback->signal_func)
    return;
  if (count > VITAMIPS_GE_MAX_SIGNALS)
    count = VITAMIPS_GE_MAX_SIGNALS;
  for (index = 0; index < count; index++)
    callback->signal_func(
        (int)vitamips_ge_signal_id(events->signals[index]),
        callback->signal_arg);
}

/* Lists outside the KU-managed arena still need bounded publication through
   K1. This includes libpspgu's small internal initialization list in the
   payload image. Application GU_DIRECT lists in the managed arena are already
   written through KU1 and must not be copied. */
static void publish_list(const uint32_t *source, uint32_t physical,
                         uint32_t word_count)
{
  volatile uint32_t *wire =
      (volatile uint32_t *)(uintptr_t)(physical | 0xa0000000u);
  uint32_t index;
  for (index = 0; index < word_count; index++)
    wire[index] = source[index];
  __asm__ volatile("sync" ::: "memory");
}

/* One GE submit may be in flight while the application keeps running: the
   ARM decodes and draws frame N while the MIPS emulates frame N+1. The
   response is drained before any next GE operation - by then it has
   normally been sitting complete for milliseconds, so the wait is ~zero.
   Sony's GE is asynchronous by nature; the synchronous request cost a 60Hz
   client 6.5ms of every frame. */
static struct {
  VitaMipsMipsGeQueue *queue;
  volatile VitaMipsGeEventBlock *events;
  uint32_t events_offset;
  uint32_t list_address;
  uint32_t offset;
  uint32_t words;
  int active;
} g_async;
static uint64_t g_async_response;

static void span_finish_state(VitaMipsMipsGeQueue *queue, int result,
                              volatile VitaMipsGeEventBlock *events,
                              uint32_t list_address, uint32_t words)
{
  queue->state = result == VITAMIPS_GE_DECODE_OK ? PSP_GE_LIST_DONE :
                 result == VITAMIPS_GE_DECODE_STALLED ?
                 PSP_GE_LIST_STALL_REACHED : result;
  if (result != VITAMIPS_GE_DECODE_OK &&
      result != VITAMIPS_GE_DECODE_STALLED) {
    /* A list the decoder rejected will never complete; leaving it pending
       wedges the FIFO and freezes every later list. Consume it: Sync
       callers still see the error state, the queue keeps draining. */
    queue->submitted = 1;
    ge_diag("decode error", queue, result);
  }
  if (result == VITAMIPS_GE_DECODE_OK) {
    queue->submitted = 1;
    if (events) {
      queue->state = PSP_GE_LIST_DRAWING_DONE;
      queue->retire_pending = 1;
      queue->has_finish = events->saw_finish != 0u;
      queue->finish_id = events->finish_id & 0xffffu;
      queue->gpu_fence = events->gpu_fence;
      queue->retire_sequence = ++g_retire_sequence;
      retire_lists(0);
    } else {
      const uint32_t *wire =
          (const uint32_t *)(uintptr_t)(list_address | 0xa0000000u);
      signal_finish(queue, find_finish_id(wire, words));
    }
  } else if (result == VITAMIPS_GE_DECODE_STALLED) {
    queue->started = 1;
    queue->sent_words = words;
  }
}

static void span_prepare_request(VitaMipsMipsGeQueue *queue, uint32_t offset,
                                 uint32_t words, uint32_t events_offset,
                                 volatile VitaMipsGeEventBlock *events)
{
  if (events) {
    volatile uint32_t *word = (volatile uint32_t *)events;
    uint32_t index;
    for (index = 0;
         index < sizeof(VitaMipsGeEventBlock) / sizeof(*word); index++)
      word[index] = 0;
  }
  clear_request();
  g_request->args[0] = vitamips_ge_submit_metadata(++g_sequence, offset);
  g_request->args[1] = words;
  g_request->args[2] = (uint32_t)queue->id |
                       (queue->started ? 0x10000u : 0u);
  g_request->args[3] = events_offset;
}

/* Wait for the in-flight submit (if any) and apply its outcome. */
static int span_drain(void)
{
  VitaMipsMipsGeQueue *queue;
  volatile VitaMipsGeEventBlock *events;
  uint32_t suspend_guard;
  int transport;
  int result;
  int pausing;

  if (!g_async.active) {
    retire_lists(0);
    return 0;
  }
  g_async.active = 0;
  queue = g_async.queue;
  events = g_async.events;
  suspend_guard = g_async.words / 2u + 4u;
  {
    /* Bring-up: mean time the application actually waits on the drained
       response - near zero when the pipeline hides the round trip. */
    static uint64_t wait_total_us;
    static uint32_t wait_count;
    uint64_t wait_start = vitamips_time_monotonic_us();
    transport = vitamips_kermit_request_finish(VITAMIPS_GE_CHANNEL);
    wait_total_us += vitamips_time_monotonic_us() - wait_start;
    if (++wait_count == 256u) {
      printf("[ge] drain wait avg=%uus over 256\n",
             (unsigned)(wait_total_us / 256u));
      wait_total_us = 0;
      wait_count = 0;
    }
  }
  for (;;) {
    if (transport != VITAMIPS_MIPS_OK) {
      /* The submit never completed (dispatcher stalled?). Leaving the list
         pending wedges the FIFO and, because clients re-enqueue the same
         address, blocks every later list too. Consume it. */
      queue->state = PSP_GE_LIST_STALL_REACHED;
      queue->submitted = 1;
      ge_diag("submit transport-fail", queue, transport);
      return -5;
    }
    g_span_count++;
    result = (int32_t)g_async_response;
    /* A PAUSE's handler sees its list as paused. */
    pausing = result == VITAMIPS_GE_DECODE_SUSPENDED && events &&
        events->signal_count != 0u &&
        vitamips_ge_signal_behavior(
            events->signals[events->signal_count - 1u]) ==
            VITAMIPS_GE_SIGNAL_PAUSE;
    if (pausing) {
      queue->paused = 1;
      queue->state = PSP_GE_LIST_QUEUED;
    }
    /* Each span executes exactly once, so its signals are delivered right
       away. */
    if (events)
      deliver_signals(queue, events);
    if (result != VITAMIPS_GE_DECODE_SUSPENDED)
      break;
    /* PAUSE waits for sceGeContinue, which resumes where the decoder stopped. */
    if (pausing) {
      queue->started = 1;
      queue->sent_words = 0u;
      return 0;
    }
    /* The SUSPEND handler ran; resume the same grant synchronously. Every
       iteration consumes at least the SIGNAL/END pair, so this
       terminates. */
    queue->started = 1;
    if (suspend_guard-- == 0u) {
      result = VITAMIPS_GE_DECODE_INVALID;
      break;
    }
    span_prepare_request(queue, g_async.offset, g_async.words,
                         g_async.events_offset, events);
    transport = vitamips_kermit_request(VITAMIPS_GE_MODE, VITAMIPS_GE_SUBMIT,
                                        VITAMIPS_GE_CHANNEL, g_request,
                                        &g_async_response);
  }
  span_finish_state(queue, result, events, g_async.list_address,
                    g_async.words);
  return result;
}

/* The length of a list with no stall: up to its first END the GE would reach. Data can
   sit inline behind a JUMP, as with sceGuGetMemory, and any word of it can look like an
   END, so the walk follows forward JUMPs within the list. A SIGNAL's END is its pair and
   does not end the list. Zero if no END is found. */
static uint32_t unstalled_list_words(const uint32_t *scan, uint32_t list_address,
                                     uint32_t limit)
{
  uint32_t base = 0u;
  uint32_t pc = 0u;
  int pause_pending = 0;
  while (pc < limit) {
    uint32_t word = scan[pc];
    uint32_t command = word >> 24;
    if (command == VITAMIPS_GE_CMD_END) {
      /* A PAUSE stops at the next FINISH, and sceGeContinue carries on past it. */
      if (pause_pending && pc > 0u && scan[pc - 1u] >> 24 == VITAMIPS_GE_CMD_FINISH) {
        pause_pending = 0;
        pc++;
        continue;
      }
      return pc + 1u;
    }
    if (command == VITAMIPS_GE_CMD_SIGNAL) {
      if (vitamips_ge_signal_behavior(word & 0x00ffffffu) == VITAMIPS_GE_SIGNAL_PAUSE)
        pause_pending = 1;
      pc += 2u;
      continue;
    }
    if (command == VITAMIPS_GE_CMD_BASE)
      base = (word << 8) & 0xff000000u;
    if (command == VITAMIPS_GE_CMD_JUMP) {
      uint32_t target = (base | (word & 0x00ffffffu)) & 0x0fffffffu;
      uint32_t start = list_address & 0x0fffffffu;
      if (target > start + pc * 4u && target < start + limit * 4u) {
        pc = (target - start) / 4u;
        continue;
      }
    }
    pc++;
  }
  return 0u;
}

static int run_span(VitaMipsMipsGeQueue *queue, int wait)
{
  uint32_t list_address;
  uint32_t stall_address;
  uint32_t offset;
  uint32_t words;
  int transport;

  if (!queue)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  span_drain();
  if (queue->submitted)
    return queue->state == PSP_GE_LIST_DONE ? 0 : queue->state;
  if (queue->paused)
    return queue->state;

  list_address = physical_address(queue->list);
  stall_address = physical_address(queue->stall);
  if (!queue->stall) {
    const uint32_t *scan;
    uint32_t list_offset;
    uint32_t limit;
    if (!list_pointer(queue->list, 4u, &list_offset))
      return VITAMIPS_GE_ERROR_ARGUMENT;
    limit = vitamips_guest_ram_span(list_offset) / 4u;
    if (limit > VITAMIPS_GE_MAX_LIST_WORDS)
      limit = VITAMIPS_GE_MAX_LIST_WORDS;
    scan = producer_list(queue->list);
    words = unstalled_list_words(scan, list_address, limit);
    if (words == 0u)
      return VITAMIPS_GE_ERROR_ARGUMENT;
  } else {
    if (stall_address < list_address ||
        ((stall_address - list_address) & 3u) != 0u)
      return VITAMIPS_GE_ERROR_ARGUMENT;
    words = (stall_address - list_address) / 4u;
  }
  if (words == 0u || words > VITAMIPS_GE_MAX_LIST_WORDS) {
    queue->state = PSP_GE_LIST_STALL_REACHED;
    return queue->state;
  }
  /* The stall has not moved: the executed prefix must not re-run. */
  if (queue->started && words <= queue->sent_words)
    return queue->state;

  if (!list_pointer(queue->list, words * 4u, &offset))
    return VITAMIPS_GE_ERROR_ARGUMENT;

  if (vitamips_ge_direct_list_range(list_address, words * 4u) ||
      vitamips_ge_user_ram_list((uint32_t)(uintptr_t)queue->list)) {
    __asm__ volatile("sync" ::: "memory");
    if (!queue->started)
      g_direct_lists++;
  } else {
    /* The list bytes are copied into the shared arena here, before the
       request is raised: the producer may rewrite its list buffer while
       the ARM still decodes this frame. */
    publish_list(producer_list(queue->list) + queue->sent_words,
                 list_address + queue->sent_words * 4u,
                 words - queue->sent_words);
    if (!queue->started)
      g_published_lists++;
  }
  g_async.events = 0;
  g_async.events_offset = 0;
  if (cdram_pointer(&g_events.block, sizeof(g_events.block),
                    &g_async.events_offset))
    g_async.events = events_uncached();
  else
    g_async.events_offset = 0;
  span_prepare_request(queue, offset, words, g_async.events_offset,
                       g_async.events);
  transport = vitamips_kermit_request_begin(VITAMIPS_GE_MODE,
                                            VITAMIPS_GE_SUBMIT,
                                            VITAMIPS_GE_CHANNEL, g_request,
                                            &g_async_response);
  if (transport != VITAMIPS_MIPS_OK) {
    queue->state = PSP_GE_LIST_STALL_REACHED;
    queue->submitted = 1;
    ge_diag("submit transport-fail", queue, transport);
    return -5;
  }
  g_gpu_pending = 1;
  g_async.queue = queue;
  g_async.list_address = list_address;
  g_async.offset = offset;
  g_async.words = words;
  g_async.active = 1;
  if (wait)
    return span_drain();
  return 0;
}

/* GE lists execute strictly in enqueue order: run every earlier pending
   list to completion first, and report the caller blocked while one of
   them remains stalled. */
static int queue_blocked(const VitaMipsMipsGeQueue *queue)
{
  for (;;) {
    VitaMipsMipsGeQueue *earliest = 0;
    int index;
    for (index = 0; index < VITAMIPS_GE_MAX_QUEUES; index++) {
      VitaMipsMipsGeQueue *candidate = &g_queues[index];
      if (!candidate->id || candidate == queue || candidate->submitted ||
          candidate->state == PSP_GE_LIST_CANCEL_DONE ||
          candidate->order >= queue->order)
        continue;
      if (!earliest || candidate->order < earliest->order)
        earliest = candidate;
    }
    if (!earliest)
      return 0;
    run_span(earliest, 1);
    if (!earliest->submitted &&
        earliest->state != PSP_GE_LIST_CANCEL_DONE)
      return 1;
  }
}

static int submit_queue(VitaMipsMipsGeQueue *queue, int wait)
{
  if (!queue)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  span_drain();
  if (queue->submitted)
    return queue->state == PSP_GE_LIST_DONE ? 0 : queue->state;
  if (queue_blocked(queue))
    return queue->state;
  return run_span(queue, wait);
}

/* The list Sony calls active_first: the earliest enqueued pending list. */
static VitaMipsMipsGeQueue *active_queue(void)
{
  VitaMipsMipsGeQueue *earliest = 0;
  int index;
  for (index = 0; index < VITAMIPS_GE_MAX_QUEUES; index++) {
    VitaMipsMipsGeQueue *candidate = &g_queues[index];
    if (!candidate->id || candidate->submitted ||
        candidate->state == PSP_GE_LIST_CANCEL_DONE)
      continue;
    if (!earliest || candidate->order < earliest->order)
      earliest = candidate;
  }
  return earliest;
}

static int gpu_wait_idle(void);

/* Any consumed list frees its slot: completed, cancelled, or drained after an
   error - otherwise eight failures exhaust the queue forever ("no-slot" wedge)
   even though nothing is pending. A list still waiting for the GPU keeps its
   slot, since its finish callback has not run. */
static VitaMipsMipsGeQueue *free_queue(void)
{
  /* Slots go in turn, like Sony's free list: a client syncing on the list before
     its last one must not find its id already reissued to that last one. */
  static int next;
  int offset;
  for (offset = 0; offset < VITAMIPS_GE_MAX_QUEUES; offset++) {
    int index = (next + offset) % VITAMIPS_GE_MAX_QUEUES;
    VitaMipsMipsGeQueue *queue = &g_queues[index];
    if (!queue->retire_pending &&
        (queue->id == 0 || queue->submitted ||
         queue->state == PSP_GE_LIST_CANCEL_DONE)) {
      next = index + 1;
      return queue;
    }
  }
  return 0;
}

static int enqueue(const void *list, void *stall, int callback_id,
                   PspGeListArgs *arg, int head)
{
  VitaMipsMipsGeQueue *active = 0;
  VitaMipsMipsGeQueue *queue;
  int index;
  if (!list)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  /* Settle the in-flight submit first: the usual client re-enqueues the
     same list address every frame, and the pending entry must reach its
     final state before the duplicate check below reads it. */
  span_drain();
  /* Sony rejects a list address that is already pending. */
  for (index = 0; index < VITAMIPS_GE_MAX_QUEUES; index++) {
    VitaMipsMipsGeQueue *candidate = &g_queues[index];
    if (candidate->id && !candidate->submitted &&
        candidate->state != PSP_GE_LIST_CANCEL_DONE &&
        physical_address(candidate->list) == physical_address(list)) {
      g_enq_dup++;
      ge_diag("enqueue dup-pending", candidate, 0);
      return VITAMIPS_GE_ERROR_BUSY;
    }
  }
  if (head) {
    /* EnQueueHead cannot displace a running head; it requires the active
       list to be paused (or none), and the inserted list starts paused
       until sceGeContinue. */
    active = active_queue();
    if (active && !active->paused)
      return VITAMIPS_GE_ERROR_INVALID_VALUE;
    /* A list still drawing on the GPU is the running head as well. */
    for (index = 0; !active && index < VITAMIPS_GE_MAX_QUEUES; index++)
      if (g_queues[index].retire_pending)
        return VITAMIPS_GE_ERROR_INVALID_VALUE;
  }
  /* Every slot waiting on the GPU is only a matter of time: wait it out. */
  queue = free_queue();
  if (!queue) {
    gpu_wait_idle();
    queue = free_queue();
  }
  if (queue) {
    index = (int)(queue - g_queues);
    memset(queue, 0, sizeof(*queue));
    queue->list = list;
    queue->stall = stall;
    queue->callback_id = callback_id;
    if (arg && arg->size >= 8u && arg->context) {
      queue->context = arg->context;
      ge_query(VITAMIPS_GE_QUERY_SAVE_CONTEXT, queue->context, 0);
    }
    queue->id = index + 1;
    queue->state = PSP_GE_LIST_QUEUED;
    if (head) {
      queue->order = active ? active->order - 1u : ++g_enqueue_order;
      queue->paused = 1;
      if (active) {
        /* The previously paused head is requeued behind the new one. */
        active->paused = 0;
      }
    } else {
      queue->order = ++g_enqueue_order;
    }
    g_last_queue = queue->id;
    {
      static uint32_t enq_ok;
      if (++enq_ok == 300u) {
        printf("[ge] enq ok=300 dup=%u noslot=%u\n",
               (unsigned)g_enq_dup, (unsigned)g_enq_noslot);
        enq_ok = 0;
        g_enq_dup = 0;
        g_enq_noslot = 0;
      }
    }
    /* Sony's GE starts executing at enqueue; clients that never sync
       (gpSP flips fire-and-forget) depend on it. A fresh GU_DIRECT list
       (stall == list) has no granted words yet and submits nothing. The
       submit is asynchronous: the response is drained before the next
       GE operation. */
    if (!head)
      submit_queue(queue, 0);
    return queue->id;
  }
  g_enq_noslot++;
  ge_diag("enqueue no-slot", 0, 0);
  return VITAMIPS_GE_ERROR_BUSY;
}

unsigned int sceGeEdramGetSize(void) { return 0x00200000u; }
unsigned int sceGeEdramGetHwSize(void) { return 0x00200000u; }
int sceGeEdramSetSize(int size)
{
  return size == 0x00200000 ? 0 : VITAMIPS_GE_ERROR_SIZE;
}
/* Emulated eDRAM must be CPU-drawable, ARM-readable memory: PSP apps write
   pixels through this pointer and libpspgu publishes display buffers
   relative to it. CDRAM base is the shared Kermit page - pointing eDRAM
   there sent sceGuDispBuffer's framebuffer into transport state. The 2 MiB
   at 0x08300000 sit between the debug framebuffer and the payload window. */
void *sceGeEdramGetAddr(void) { return (void *)VITAMIPS_GE_EDRAM_PSP_ADDR; }

int sceGeListEnQueue(const void *list, void *stall, int cbid,
                     PspGeListArgs *arg)
{
  return enqueue(list, stall, cbid, arg, 0);
}

int sceGeListEnQueueHead(const void *list, void *stall, int cbid,
                         PspGeListArgs *arg)
{
  return enqueue(list, stall, cbid, arg, 1);
}

int sceGeListUpdateStallAddr(int qid, void *stall)
{
  VitaMipsMipsGeQueue *queue = find_queue(qid);
  int result;
  if (!queue || !stall)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  if (queue->submitted)
    return 0;
  queue->stall = stall;
  queue->state = PSP_GE_LIST_QUEUED;
  /* The GE consumes newly granted words immediately; this is what makes a
     SUSPEND handler observable before commands recorded after it run. */
  result = submit_queue(queue, 0);
  return result < 0 ? result : 0;
}

/* A drained span only means ARM decoded it into asynchronous GXM scenes.
   PSP sync also means the GE finished writing memory (framebuffer, depth,
   copies), so blocking syncs wait for the GPU to retire the last scene. */
static int gpu_wait_idle(void)
{
  uint64_t response;
  int transport;
  span_drain();
  if (!g_gpu_pending) {
    retire_lists(1);
    return 0;
  }
  clear_request();
  g_request->args[0] = vitamips_ge_submit_metadata(++g_sequence, 0u);
  g_request->args[2] = VITAMIPS_GE_SUBMIT_GPU_WAIT;
  transport = vitamips_kermit_request(VITAMIPS_GE_MODE, VITAMIPS_GE_SUBMIT,
                                      VITAMIPS_GE_CHANNEL, g_request,
                                      &response);
  if (transport != VITAMIPS_MIPS_OK ||
      (int32_t)response != VITAMIPS_GE_DECODE_OK) {
    ge_diag("gpu-wait fail", 0,
            transport != VITAMIPS_MIPS_OK ? transport : (int32_t)response);
    /* Nothing will retire these later; consume them instead of wedging. */
    retire_lists(1);
    return -5;
  }
  g_gpu_pending = 0;
  retire_lists(1);
  return 0;
}

int sceKernelDelayThread(unsigned int delay);

/* ARM publishes the retired fence about every millisecond. Gives up after a second, for
   the caller to wait the long way. */
static int wait_for_fence(uint32_t fence)
{
  uint64_t start = vitamips_time_monotonic_us();
  if (fence == 0u)
    return 0;
  while ((int32_t)(*(volatile uint32_t *)VITAMIPS_GE_RETIRED_ADDR - fence) < 0) {
    if (vitamips_time_monotonic_us() - start > 1000000u)
      return 0;
    sceKernelDelayThread(100);
  }
  return 1;
}

int sceGeListSync(int qid, int sync_type)
{
  VitaMipsMipsGeQueue *queue = find_queue(qid);
  int result;
  if (!queue || (sync_type != 0 && sync_type != 1))
    return VITAMIPS_GE_ERROR_ARGUMENT;
  if (sync_type == 1) {
    span_drain();
    return queue->paused ? VITAMIPS_GE_LIST_PAUSED : queue->state;
  }
  /* A submitted list has its fence already, and the span in flight belongs to a
     later one: nothing here needs to wait for ARM to finish decoding that. */
  if (!queue->submitted) {
    result = submit_queue(queue, 1);
    if (result < 0)
      return result;
  }
  /* This list's own fence, not the latest: a client checking that an older list is
     done should not wait for the frame it has just submitted. */
  if (queue->retire_pending && wait_for_fence(queue->gpu_fence)) {
    retire_lists(0);
    return queue->state;
  }
  /* A list already retired is done with the GPU; only one with no fence to go by
     has to wait for everything. */
  if (queue->retire_pending && (result = gpu_wait_idle()) < 0)
    return result;
  return queue->state;
}

int sceGeDrawSync(int sync_type)
{
  int index;
  int state = PSP_GE_LIST_DONE;
  if (sync_type != 0 && sync_type != 1)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  span_drain();
  if (sync_type == 0) {
    int result;
    for (index = 0; index < VITAMIPS_GE_MAX_QUEUES; index++) {
      VitaMipsMipsGeQueue *queue = &g_queues[index];
      if (!queue->id || queue->state == PSP_GE_LIST_CANCEL_DONE ||
          queue->submitted)
        continue;
      result = submit_queue(queue, 1);
      if (result < 0)
        return result;
    }
    result = gpu_wait_idle();
    if (result < 0)
      return result;
  }
  for (index = 0; index < VITAMIPS_GE_MAX_QUEUES; index++) {
    const VitaMipsMipsGeQueue *queue = &g_queues[index];
    if (!queue->id || queue->state == PSP_GE_LIST_CANCEL_DONE ||
        queue->state == PSP_GE_LIST_DONE)
      continue;
    /* Sony reports DRAWING while the GE owes work; a stalled list wins since
       it will not finish until the application grants more words. */
    if (state != PSP_GE_LIST_STALL_REACHED)
      state = queue->state;
  }
  return state;
}

int sceGeListDeQueue(int qid)
{
  VitaMipsMipsGeQueue *queue = find_queue(qid);
  if (!queue)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  span_drain();
  queue->state = PSP_GE_LIST_CANCEL_DONE;
  queue->submitted = 1;
  queue->retire_pending = 0;
  return 0;
}

int sceGeSetCallback(PspGeCallbackData *callback)
{
  int index;
  if (!callback)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  for (index = 0; index < VITAMIPS_GE_MAX_CALLBACKS; index++)
    if (!g_callbacks[index].signal_func && !g_callbacks[index].finish_func) {
      g_callbacks[index] = *callback;
      return index;
    }
  return VITAMIPS_GE_ERROR_BUSY;
}

int sceGeUnsetCallback(int callback_id)
{
  if (callback_id < 0 || callback_id >= VITAMIPS_GE_MAX_CALLBACKS)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  memset(&g_callbacks[callback_id], 0, sizeof(g_callbacks[callback_id]));
  return 0;
}

int sceGeBreak(int mode, PspGeBreakParam *parameter)
{
  VitaMipsMipsGeQueue *active;
  (void)parameter;
  if (mode != 0 && mode != 1)
    return VITAMIPS_GE_ERROR_ARGUMENT; /* Sony: SCE_ERROR_INVALID_MODE */
  span_drain();
  active = active_queue();
  if (!active)
    return VITAMIPS_GE_ERROR_ALREADY;
  if (mode == 1) {
    /* Reset the whole queue. */
    memset(g_queues, 0, sizeof(g_queues));
    g_last_queue = -1;
    return 0;
  }
  if (active->paused)
    return VITAMIPS_GE_ERROR_ALREADY;
  active->paused = 1;
  return active->id;
}

int sceGeContinue(void)
{
  VitaMipsMipsGeQueue *active = active_queue();
  int result;
  if (!active)
    return 0;
  if (!active->paused)
    return VITAMIPS_GE_ERROR_ALREADY;
  active->paused = 0;
  result = submit_queue(active, 1);
  return result < 0 ? result : 0;
}

int sceGeEdramSetAddrTranslation(int width)
{
  int previous = g_edram_translation;
  if (width != 0 && width != 512 && width != 1024 &&
      width != 2048 && width != 4096)
    return VITAMIPS_GE_ERROR_INVALID_VALUE;
  g_edram_translation = width;
  return previous;
}

static int ge_query(uint32_t query, const void *buffer, uint64_t *response)
{
  uint64_t local;
  int transport;
  span_drain();
  if (buffer) {
    /* ARM reads or writes this through memory; leave nothing dirty or stale. */
    uint32_t bytes = (query & 0xffu) == VITAMIPS_GE_QUERY_GET_MATRIX ? 64u :
        (query & 0xffu) == VITAMIPS_GE_QUERY_GET_STACK ? 32u :
        VITAMIPS_GE_CONTEXT_WORDS * 4u;
    vitamips_cache_writeback_invalidate_range(buffer, bytes);
  }
  clear_request();
  g_request->args[0] = vitamips_ge_submit_metadata(
      ++g_sequence, buffer ? physical_address(buffer) -
                                 VITAMIPS_CDRAM_PSP_BASE : 0u);
  g_request->args[2] = VITAMIPS_GE_SUBMIT_QUERY;
  g_request->args[3] = query;
  transport = vitamips_kermit_request(VITAMIPS_GE_MODE, VITAMIPS_GE_SUBMIT,
                                      VITAMIPS_GE_CHANNEL, g_request, &local);
  if (transport != VITAMIPS_MIPS_OK || (int32_t)local != VITAMIPS_GE_DECODE_OK)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  if (response)
    *response = local;
  return 0;
}

unsigned int sceGeGetCmd(int command)
{
  uint64_t response = 0u;
  if (command < 0 || command > 255 ||
      ge_query(VITAMIPS_GE_QUERY_GET_COMMAND | ((uint32_t)command << 8), 0,
               &response) < 0)
    return 0u;
  return (unsigned int)(response >> 32);
}

int sceGeGetMtx(int type, void *matrix)
{
  uint32_t scratch[16] __attribute__((aligned(64))) = {0u};
  uint32_t count = type == 10 ? 16u : 12u;
  uint32_t index;
  int result;
  if (type < 0 || type > 11 || !matrix)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  result = ge_query(VITAMIPS_GE_QUERY_GET_MATRIX | ((uint32_t)type << 8), scratch,
                    0);
  if (result < 0)
    return result;
  /* The GE's own registers: 24 bits, a float without its low byte (gpu/ge/get). */
  for (index = 0u; index < count; index++)
    ((uint32_t *)matrix)[index] = scratch[index] >> 8;
  return 0;
}

int sceGeSaveContext(PspGeContext *context)
{
  int result;
  if (!context)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  if (active_queue())
    return VITAMIPS_GE_ERROR_BUSY;
  if ((result = gpu_wait_idle()) < 0)
    return result;
  return ge_query(VITAMIPS_GE_QUERY_SAVE_CONTEXT, context, 0);
}

int sceGeRestoreContext(const PspGeContext *context)
{
  int result;
  if (!context)
    return VITAMIPS_GE_ERROR_ARGUMENT;
  if (active_queue())
    return VITAMIPS_GE_ERROR_BUSY;
  if ((result = gpu_wait_idle()) < 0)
    return result;
  return ge_query(VITAMIPS_GE_QUERY_RESTORE_CONTEXT, context, 0);
}

int sceGeGetStack(int stack_id, PspGeStack *stack)
{
  uint32_t scratch[8] __attribute__((aligned(64)));
  uint64_t response = 0u;
  int result;
  result = ge_query(VITAMIPS_GE_QUERY_GET_STACK |
                        ((uint32_t)(stack_id < 0 ? 0 : stack_id) << 8),
                    stack ? scratch : 0, &response);
  if (result < 0)
    return result;
  if (stack && stack_id >= 0)
    memcpy(stack, scratch, sizeof(*stack));
  return (int)(response >> 32);
}
