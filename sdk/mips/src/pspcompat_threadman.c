#include <pspkerror.h>
#include <pspthreadman.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <vitamips/mips/module.h>
#include <vitamips/mips/threadman.h>
#include <vitamips/mips/time.h>

#define VITAMIPS_MAX_THREADS 16
#define VITAMIPS_MAIN_THREAD_ID 1
#define VITAMIPS_MIN_STACK 0x400u
#define VITAMIPS_MAX_EVENT_FLAGS 16

enum VitaMipsWaitType {
  VITAMIPS_WAIT_NONE = 0,
  VITAMIPS_WAIT_SLEEP,
  VITAMIPS_WAIT_DELAY,
  VITAMIPS_WAIT_THREAD_END
};

typedef struct VitaMipsThreadContext {
  uint32_t s[8];
  uint32_t fp;
  uint32_t sp;
  uint32_t gp;
  uint32_t ra;
  uint32_t f[12];
  uint32_t fcsr;
} VitaMipsThreadContext;

typedef struct VitaMipsThread {
  VitaMipsThreadContext context;
  SceUID id;
  char name[32];
  SceKernelThreadEntry entry;
  void *stack;
  uint32_t stack_size;
  void *argument;
  SceSize argument_size;
  uint32_t attr;
  int initial_priority;
  int priority;
  int state;
  int wait_type;
  SceUID wait_id;
  int wakeup_count;
  int exit_status;
  uint64_t wake_time;
  int delete_on_exit;
} VitaMipsThread;

_Static_assert(sizeof(VitaMipsThreadContext) == 100,
               "thread context assembly layout");

static VitaMipsThread g_threads[VITAMIPS_MAX_THREADS];
static int g_current;
static int g_initialized;
static SceUID g_next_id = VITAMIPS_MAIN_THREAD_ID + 1;

typedef struct VitaMipsEventFlag {
  SceUID id;
  uint32_t bits;
} VitaMipsEventFlag;

static VitaMipsEventFlag g_event_flags[VITAMIPS_MAX_EVENT_FLAGS];
static SceUID g_next_event_id = 0x1000;

extern void vitamips_thread_context_switch(VitaMipsThreadContext *from,
                                           VitaMipsThreadContext *to);
static void thread_trampoline(void);

static void reset_thread_context(VitaMipsThread *thread)
{
  uintptr_t stack_top;
  uintptr_t gp;
  memset(&thread->context, 0, sizeof(thread->context));
  stack_top = ((uintptr_t)thread->stack + thread->stack_size) &
              ~(uintptr_t)15u;
  __asm__ volatile("move %0, $gp" : "=r"(gp));
  thread->context.sp = (uint32_t)(stack_top - 32u);
  thread->context.gp = (uint32_t)gp;
  thread->context.ra = (uint32_t)(uintptr_t)thread_trampoline;
}

static VitaMipsThread *find_thread(SceUID id)
{
  int index;
  for (index = 0; index < VITAMIPS_MAX_THREADS; index++)
    if (g_threads[index].id == id)
      return &g_threads[index];
  return 0;
}

static void release_thread(VitaMipsThread *thread)
{
  if (!thread || thread == &g_threads[g_current])
    return;
  free(thread->argument);
  free(thread->stack);
  memset(thread, 0, sizeof(*thread));
}

static void reap_deleted(void)
{
  int index;
  for (index = 0; index < VITAMIPS_MAX_THREADS; index++)
    if (index != g_current && g_threads[index].id &&
        g_threads[index].state == PSP_THREAD_STOPPED &&
        g_threads[index].delete_on_exit)
      release_thread(&g_threads[index]);
}

static void wake_expired(void)
{
  uint64_t now = vitamips_time_monotonic_us();
  int index;
  for (index = 0; index < VITAMIPS_MAX_THREADS; index++) {
    VitaMipsThread *thread = &g_threads[index];
    if (thread->id && thread->state == PSP_THREAD_WAITING &&
        thread->wake_time && now >= thread->wake_time) {
      thread->wake_time = 0;
      thread->wait_type = VITAMIPS_WAIT_NONE;
      thread->wait_id = 0;
      thread->state = PSP_THREAD_READY;
    }
  }
}

static int next_ready(void)
{
  int best = -1;
  int best_priority = 0x7fffffff;
  int step;
  for (step = 1; step <= VITAMIPS_MAX_THREADS; step++) {
    int index = (g_current + step) % VITAMIPS_MAX_THREADS;
    VitaMipsThread *thread = &g_threads[index];
    if (thread->id && thread->state == PSP_THREAD_READY &&
        thread->priority < best_priority) {
      best = index;
      best_priority = thread->priority;
    }
  }
  return best;
}

static void schedule(int current_state)
{
  VitaMipsThread *old;
  VitaMipsThread *next;
  int selected;
  if (!g_initialized)
    return;
  old = &g_threads[g_current];
  if (old->state == PSP_THREAD_RUNNING)
    old->state = current_state;
  for (;;) {
    reap_deleted();
    wake_expired();
    selected = next_ready();
    if (selected >= 0)
      break;
    if (old->state == PSP_THREAD_READY) {
      old->state = PSP_THREAD_RUNNING;
      return;
    }
  }
  if (selected == g_current) {
    old->state = PSP_THREAD_RUNNING;
    return;
  }
  next = &g_threads[selected];
  g_current = selected;
  next->state = PSP_THREAD_RUNNING;
  vitamips_thread_context_switch(&old->context, &next->context);
}

static void thread_trampoline(void)
{
  VitaMipsThread *thread = &g_threads[g_current];
  int status = thread->entry(thread->argument_size, thread->argument);
  sceKernelExitThread(status);
  for (;;) { }
}

static int threadman_start(void *context)
{
  VitaMipsThread *main_thread;
  (void)context;
  memset(g_threads, 0, sizeof(g_threads));
  memset(g_event_flags, 0, sizeof(g_event_flags));
  main_thread = &g_threads[0];
  main_thread->id = VITAMIPS_MAIN_THREAD_ID;
  memcpy(main_thread->name, "VitaMipsMain", 13);
  main_thread->initial_priority = 32;
  main_thread->priority = 32;
  main_thread->state = PSP_THREAD_RUNNING;
  g_current = 0;
  g_initialized = 1;
  return 0;
}

static void threadman_stop(void *context)
{
  int index;
  (void)context;
  for (index = 1; index < VITAMIPS_MAX_THREADS; index++)
    release_thread(&g_threads[index]);
  g_initialized = 0;
}

VITAMIPS_DEFINE_MODULE(g_threadman_module, "threadman", 10,
                       threadman_start, threadman_stop, 0);

void vitamips_thread_yield(void)
{
  schedule(PSP_THREAD_READY);
}

SceUID sceKernelCreateThread(const char *name, SceKernelThreadEntry entry,
                             int init_priority, int stack_size, SceUInt attr,
                             SceKernelThreadOptParam *option)
{
  VitaMipsThread *thread = 0;
  int index;
  (void)option;
  if (!name || !entry)
    return SCE_KERNEL_ERROR_ILLEGAL_ENTRY;
  if (init_priority <= 0 || init_priority >= 128)
    return SCE_KERNEL_ERROR_ILLEGAL_PRIORITY;
  if (stack_size < (int)VITAMIPS_MIN_STACK)
    return SCE_KERNEL_ERROR_ILLEGAL_STACK_SIZE;
  for (index = 1; index < VITAMIPS_MAX_THREADS; index++)
    if (!g_threads[index].id) {
      thread = &g_threads[index];
      break;
    }
  if (!thread)
    return SCE_KERNEL_ERROR_NO_MEMORY;
  memset(thread, 0, sizeof(*thread));
  thread->stack = malloc((size_t)stack_size);
  if (!thread->stack)
    return SCE_KERNEL_ERROR_NO_MEMORY;
  thread->id = g_next_id++;
  thread->entry = entry;
  thread->stack_size = (uint32_t)stack_size;
  thread->attr = attr;
  thread->initial_priority = init_priority;
  thread->priority = init_priority;
  thread->state = PSP_THREAD_STOPPED;
  strncpy(thread->name, name, sizeof(thread->name) - 1u);
  return thread->id;
}

int sceKernelDeleteThread(SceUID id)
{
  VitaMipsThread *thread = find_thread(id);
  if (!thread || id == VITAMIPS_MAIN_THREAD_ID)
    return SCE_KERNEL_ERROR_UNKNOWN_THID;
  if (thread->state != PSP_THREAD_STOPPED)
    return SCE_KERNEL_ERROR_NOT_DORMANT;
  release_thread(thread);
  return 0;
}

int sceKernelStartThread(SceUID id, SceSize argument_size, void *argument)
{
  VitaMipsThread *thread = find_thread(id);
  if (!thread)
    return SCE_KERNEL_ERROR_UNKNOWN_THID;
  if (thread->state != PSP_THREAD_STOPPED || thread->entry == 0)
    return SCE_KERNEL_ERROR_NOT_DORMANT;
  if (argument_size && !argument)
    return SCE_KERNEL_ERROR_ILLEGAL_ENTRY;
  free(thread->argument);
  thread->argument = 0;
  if (argument_size) {
    thread->argument = malloc(argument_size);
    if (!thread->argument)
      return SCE_KERNEL_ERROR_NO_MEMORY;
    memcpy(thread->argument, argument, argument_size);
  }
  thread->argument_size = argument_size;
  reset_thread_context(thread);
  thread->exit_status = SCE_KERNEL_ERROR_DORMANT;
  thread->state = PSP_THREAD_READY;
  vitamips_thread_yield();
  return 0;
}

static void wake_thread_waiters(SceUID id)
{
  int index;
  for (index = 0; index < VITAMIPS_MAX_THREADS; index++) {
    VitaMipsThread *thread = &g_threads[index];
    if (thread->id && thread->state == PSP_THREAD_WAITING &&
        thread->wait_type == VITAMIPS_WAIT_THREAD_END &&
        thread->wait_id == id) {
      thread->wait_type = VITAMIPS_WAIT_NONE;
      thread->wait_id = 0;
      thread->wake_time = 0;
      thread->state = PSP_THREAD_READY;
    }
  }
}

static int exit_current(int status, int delete_on_exit)
    __attribute__((noreturn));

static int exit_current(int status, int delete_on_exit)
{
  VitaMipsThread *thread = &g_threads[g_current];
  thread->exit_status = status;
  thread->delete_on_exit = delete_on_exit;
  thread->state = PSP_THREAD_STOPPED;
  wake_thread_waiters(thread->id);
  schedule(PSP_THREAD_STOPPED);
  for (;;) { }
}

int sceKernelExitThread(int status) { return exit_current(status, 0); }
int sceKernelExitDeleteThread(int status) { return exit_current(status, 1); }

int sceKernelDelayThread(SceUInt delay)
{
  VitaMipsThread *thread = &g_threads[g_current];
  if (delay == 0) {
    vitamips_thread_yield();
    return 0;
  }
  thread->wait_type = VITAMIPS_WAIT_DELAY;
  thread->wake_time = vitamips_time_monotonic_us() + delay;
  schedule(PSP_THREAD_WAITING);
  return 0;
}

int sceKernelDelayThreadCB(SceUInt delay) { return sceKernelDelayThread(delay); }

/* Sony's system time is a free-running microsecond counter, the same unit the
   scheduler already runs on. Applications use the Low variant as a cheap
   frame/profiling stamp, so it must be truncation of the wide value rather
   than an independent clock. */
SceInt64 sceKernelGetSystemTimeWide(void)
{
  return (SceInt64)vitamips_time_monotonic_us();
}

int sceKernelGetSystemTime(SceKernelSysClock *clock)
{
  uint64_t now;
  if (!clock)
    return SCE_KERNEL_ERROR_ILLEGAL_ADDR;
  now = vitamips_time_monotonic_us();
  clock->low = (SceUInt32)now;
  clock->hi = (SceUInt32)(now >> 32);
  return 0;
}

unsigned int sceKernelGetSystemTimeLow(void)
{
  return (unsigned int)vitamips_time_monotonic_us();
}

int sceKernelSleepThread(void)
{
  VitaMipsThread *thread = &g_threads[g_current];
  if (thread->wakeup_count > 0) {
    thread->wakeup_count--;
    return 0;
  }
  thread->wait_type = VITAMIPS_WAIT_SLEEP;
  thread->wake_time = 0;
  schedule(PSP_THREAD_WAITING);
  return 0;
}

int sceKernelSleepThreadCB(void) { return sceKernelSleepThread(); }

int sceKernelWakeupThread(SceUID id)
{
  VitaMipsThread *thread = find_thread(id);
  if (!thread)
    return SCE_KERNEL_ERROR_UNKNOWN_THID;
  if (thread->state == PSP_THREAD_WAITING &&
      thread->wait_type == VITAMIPS_WAIT_SLEEP) {
    thread->wait_type = VITAMIPS_WAIT_NONE;
    thread->state = PSP_THREAD_READY;
  } else {
    thread->wakeup_count++;
  }
  return 0;
}

int sceKernelWaitThreadEnd(SceUID id, SceUInt *timeout)
{
  VitaMipsThread *target = find_thread(id);
  VitaMipsThread *current = &g_threads[g_current];
  if (!target || target == current)
    return SCE_KERNEL_ERROR_UNKNOWN_THID;
  if (target->state == PSP_THREAD_STOPPED)
    return 0;
  current->wait_type = VITAMIPS_WAIT_THREAD_END;
  current->wait_id = id;
  current->wake_time = timeout && *timeout
                           ? vitamips_time_monotonic_us() + *timeout : 0;
  schedule(PSP_THREAD_WAITING);
  return target->state == PSP_THREAD_STOPPED ? 0 : SCE_KERNEL_ERROR_WAIT_TIMEOUT;
}

int sceKernelWaitThreadEndCB(SceUID id, SceUInt *timeout)
{
  return sceKernelWaitThreadEnd(id, timeout);
}

int sceKernelGetThreadId(void)
{
  return g_initialized ? g_threads[g_current].id : VITAMIPS_MAIN_THREAD_ID;
}

int sceKernelGetThreadCurrentPriority(void)
{
  return g_threads[g_current].priority;
}

int sceKernelChangeThreadPriority(SceUID id, int priority)
{
  VitaMipsThread *thread;
  if (id == 0)
    id = sceKernelGetThreadId();
  thread = find_thread(id);
  if (!thread)
    return SCE_KERNEL_ERROR_UNKNOWN_THID;
  if (priority <= 0 || priority >= 128)
    return SCE_KERNEL_ERROR_ILLEGAL_PRIORITY;
  thread->priority = priority;
  vitamips_thread_yield();
  return 0;
}

int sceKernelRotateThreadReadyQueue(int priority)
{
  (void)priority;
  vitamips_thread_yield();
  return 0;
}

int sceKernelGetThreadExitStatus(SceUID id)
{
  VitaMipsThread *thread = find_thread(id);
  return thread ? thread->exit_status : (int)SCE_KERNEL_ERROR_UNKNOWN_THID;
}

SceUID sceKernelCreateEventFlag(const char *name, int attr, int bits,
                                SceKernelEventFlagOptParam *option)
{
  int index;
  (void)attr;
  (void)option;
  if (!name)
    return SCE_KERNEL_ERROR_ILLEGAL_ENTRY;
  for (index = 0; index < VITAMIPS_MAX_EVENT_FLAGS; index++)
    if (!g_event_flags[index].id) {
      g_event_flags[index].id = g_next_event_id++;
      g_event_flags[index].bits = (uint32_t)bits;
      return g_event_flags[index].id;
    }
  return SCE_KERNEL_ERROR_NO_MEMORY;
}

static VitaMipsEventFlag *find_event_flag(SceUID id)
{
  int index;
  for (index = 0; index < VITAMIPS_MAX_EVENT_FLAGS; index++)
    if (g_event_flags[index].id == id)
      return &g_event_flags[index];
  return 0;
}

int sceKernelSetEventFlag(SceUID id, uint32_t bits)
{
  VitaMipsEventFlag *event = find_event_flag(id);
  if (!event)
    return SCE_KERNEL_ERROR_UNKNOWN_UID;
  event->bits |= bits;
  return 0;
}

int sceKernelClearEventFlag(SceUID id, uint32_t bits)
{
  VitaMipsEventFlag *event = find_event_flag(id);
  if (!event)
    return SCE_KERNEL_ERROR_UNKNOWN_UID;
  event->bits &= bits;
  return 0;
}

int sceKernelDeleteEventFlag(SceUID id)
{
  VitaMipsEventFlag *event = find_event_flag(id);
  if (!event)
    return SCE_KERNEL_ERROR_UNKNOWN_UID;
  memset(event, 0, sizeof(*event));
  return 0;
}
