#include <stdint.h>

#include <pspthreadman.h>

#include <vitamips/mips/cdram.h>
#include <vitamips/mips/module.h>
#include <vitamips/mips/kermit_hw.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/power_protocol.h>

#include "power_internal.h"

#define REG32(address) (*(volatile uint32_t *)(address))

#define VITAMIPS_POWER_VIRQ             10u
#define VITAMIPS_BFC_BASE               0xBFC00000u
#define VITAMIPS_BFC_SNAPSHOT_SIZE      0x1000u
#define VITAMIPS_POWER_DESCRIPTOR_WORD  0xBFC001FCu
#define VITAMIPS_FUSE_ID_WORD0          0xBC100090u
#define VITAMIPS_FUSE_ID_WORD1          0xBC100094u
#define VITAMIPS_KERMIT_SUSPEND_REQUEST 0xABD78000u
#define VITAMIPS_INTC_PACKED_ROUTE_MASK ((3u << 6) | (3u << 14))

extern int vitamips_power_context_save(void);
extern void vitamips_power_resume_entry(void);

typedef struct VitaMipsIntcState {
  uint32_t enable0;
  uint32_t packed_routes;
} VitaMipsIntcState;

/* pcff's descriptor and BFC snapshot must outlive the interrupted stack and
   remain reachable by physical memory after Compat resets Allegrex. */
static VitaMipsPowerDescriptor g_power_descriptor
    __attribute__((aligned(128)));
static uint32_t g_bfc_snapshot[VITAMIPS_BFC_SNAPSHOT_SIZE / sizeof(uint32_t)]
    __attribute__((aligned(64)));
static VitaMipsIntcState g_intc_state;
static volatile uint32_t g_power_pending;
static volatile int g_power_worker_running;
static SceUID g_power_thread = -1;

static void snapshot_bfc(void);

static void arm_cold_resume(void)
{
  uint32_t descriptor_address =
      (uint32_t)(uintptr_t)&g_power_descriptor | 1u;
  uint32_t encoded;

  /* kermit_power performs this sequence inside its power worker for every
     suspend request, immediately before the per-cycle BFC snapshot. The
     descriptor and BFC001FC are consumed by a cold boot and must not be
     treated as one-time bootstrap state. */
  vitamips_power_descriptor_init(
      &g_power_descriptor,
      (uint32_t)(uintptr_t)vitamips_power_resume_entry,
      0);
  vitamips_cache_writeback_range(&g_power_descriptor,
                                 sizeof(g_power_descriptor));

  encoded = vitamips_power_descriptor_encode(
      descriptor_address,
      REG32(VITAMIPS_FUSE_ID_WORD0),
      REG32(VITAMIPS_FUSE_ID_WORD1));
  REG32(VITAMIPS_POWER_DESCRIPTOR_WORD) = encoded;
  __asm__ volatile ("sync" ::: "memory");

  snapshot_bfc();
  vitamips_cache_writeback_range(g_bfc_snapshot,
                                 sizeof(g_bfc_snapshot));
}

static void compat_bus_barrier(void)
{
  __asm__ volatile ("sync" ::: "memory");
  REG32(0xBD000004) = 0xf;
  while (REG32(0xBD000004) != 0) { }
  while (REG32(0xBD000000) != 0xf) { }
}

static void snapshot_bfc(void)
{
  volatile const uint32_t *source =
      (volatile const uint32_t *)VITAMIPS_BFC_BASE;
  uint32_t i;
  for (i = 0; i < VITAMIPS_BFC_SNAPSHOT_SIZE / sizeof(uint32_t); i++)
    g_bfc_snapshot[i] = source[i];
}

static void restore_bfc(void)
{
  volatile uint32_t *destination = (volatile uint32_t *)VITAMIPS_BFC_BASE;
  uint32_t i;
  for (i = 0; i < VITAMIPS_BFC_SNAPSHOT_SIZE / sizeof(uint32_t); i++)
    destination[i] = g_bfc_snapshot[i];
  __asm__ volatile ("sync" ::: "memory");
}

static void restore_bfc_for_cold_resume(void)
{
  volatile uint32_t *bfc = (volatile uint32_t *)VITAMIPS_BFC_BASE;
  uint32_t live_words[8];
  uint32_t i;

  /* pcff saves these live cold-bootstrap words before replacing the page,
     then puts them back after the 4 KiB copy. */
  for (i = 0; i < 8; i++)
    live_words[i] = bfc[0x200u / sizeof(uint32_t) + i];
  restore_bfc();
  for (i = 0; i < 8; i++)
    bfc[0x200u / sizeof(uint32_t) + i] = live_words[i];
  __asm__ volatile ("sync" ::: "memory");
}

static void restore_kermit_registers(void)
{
  /* kermit.elf's 0x10000 system-event path. */
  REG32(0xBC300040) = 0xffffffffu;
  REG32(0xBC300044) = 0;
  REG32(0xBC300048) = 0xffffffffu;
  REG32(0xBC30004c) = 0;
  REG32(0xBC300050) = 0;
  REG32(0xBC300038) = (REG32(0xBC300038) & 0x4002u) | 0xffff07f0u;
  __asm__ volatile ("sync" ::: "memory");
}

static void suspend_interrupt_controller(void)
{
  uint32_t routes = REG32(VITAMIPS_INTC_ROUTE_ADDR);
  uint32_t priorities = REG32(VITAMIPS_INTC_PRIORITY_ADDR);

  /* Exact pcff interruptman SuspendIntc/sub_1080 representation. The four
     priority bits live in BC300028 while the remaining routing bits live in
     BC300018, so interruptman packs both into its second saved word. */
  g_intc_state.enable0 = REG32(VITAMIPS_INTC_ENABLE0_ADDR);
  routes = (routes & ~VITAMIPS_INTC_PACKED_ROUTE_MASK) |
           ((priorities & 3u) << 6) |
           (((priorities >> 2) & 3u) << 14);
  g_intc_state.packed_routes = routes;

  /* sub_10A8 with a zero state still forces the four system sources and
     bit 29, exactly as Sony's suspend handler does. */
  REG32(VITAMIPS_INTC_ENABLE0_ADDR) = VITAMIPS_INTC_SYSTEM_ENABLE0;
  REG32(VITAMIPS_INTC_ROUTE_ADDR) = 0;
  REG32(VITAMIPS_INTC_PRIORITY_ADDR) = 0;
  __asm__ volatile ("sync" ::: "memory");
}

static void resume_interrupt_controller(void)
{
  uint32_t routes = g_intc_state.packed_routes;
  uint32_t priorities = ((routes >> 6) & 3u) |
                        (((routes >> 14) & 3u) << 2);

  /* Exact pcff interruptman ResumeIntc/sub_10A8 inverse. In particular this
     restores the saved bit 31 enable instead of manufacturing a new edge or
     assuming the rest of the controller mask. */
  routes &= ~VITAMIPS_INTC_PACKED_ROUTE_MASK;
  REG32(VITAMIPS_INTC_ENABLE0_ADDR) =
      g_intc_state.enable0 | VITAMIPS_INTC_SYSTEM_ENABLE0;
  REG32(VITAMIPS_INTC_ROUTE_ADDR) = routes;
  REG32(VITAMIPS_INTC_PRIORITY_ADDR) = priorities;
  __asm__ volatile ("sync" ::: "memory");
}

/* Entry reached by vitamips_power_resume_entry on Compat's cold stack. Keep
   this separate from the descriptor callback: the assembly tail must perform
   the non-local return through the complete 1024-byte Allegrex context. */
void vitamips_power_cold_resume(void)
{
  restore_bfc_for_cold_resume();
}

static void power_interrupt(void)
{
  /* kermit_power's VIRQ 10 handler only sets bit 0x20 on its worker event
     flag.  In particular, it does not save the cold-resume context from the
     exception stack.  The runtime clears the BFC008C0 interrupt slot after
     this handler returns; the normal-context service below therefore also
     snapshots the already-consumed interrupt state, like Sony's worker. */
  g_power_pending = 1;
  /* kermit_power's VIRQ handler sets bit 0x20 on ScePowerMain's event flag.
     Our ThreadMan sleep/wakeup pair is the same handoff: the full context
     save still runs after the exception handler has returned. */
  if (g_power_thread >= 0)
    sceKernelWakeupThread(g_power_thread);
}

int vitamips_mips_power_is_pending(void)
{
  return g_power_pending != 0;
}

void vitamips_mips_power_service(void)
{
  if (!g_power_pending)
    return;
  /* Sony's ScePowerMain waits for Kernel PowerLock users before dispatching
     suspend handlers.  sceKermitRequest is one such user.  Close the gate
     in request_begin (g_power_pending is already set) and finish every
     published request while the ARM route workers are still runnable. */
  if (vitamips_kermit_quiesce_for_suspend() != VITAMIPS_MIPS_OK)
    return;
  g_power_pending = 0;

  /* sceKernelDispatchSuspendHandlers runs InterruptMan's priority-29
     handler before Kermit's system event and the sysmem context save. */
  suspend_interrupt_controller();

  /* kermit_power dispatches system event 0x4000 before it signs the
     descriptor and snapshots BFC, not in the terminal path after the
     context save. */
  REG32(0xBC300038) &= 0x4002u;
  __asm__ volatile ("sync" ::: "memory");

  arm_cold_resume();

  /* The real sceSuspendForKernel save returns zero before power-off and the
     value supplied by its restore routine after a cold boot. */
  if (vitamips_power_context_save() != 0) {
    /* The cold callback only restores BFC and performs the sysmem longjmp.
       kermit_power restores the Kermit interrupt registers later, from its
       normal worker, via system event 0x10000.  Doing this on the cold stack
       is early enough to be overwritten by the remaining resume sequence
       and leaves the next VIRQ edge disarmed. */
    /* Compat's cold boot resets BC000000..0c.  The CDRAM region registry is
       ordinary preserved RAM, so without replaying it gpSP resumes with its
       0x08300000-0x084fffff VRAM window closed and the first store to
       0x08400000 raises DBE.  Restore visibility before any guest thread can
       run again. */
    vitamips_cdram_user_regions_resume();
    resume_interrupt_controller();
    restore_kermit_registers();
    return;
  }

  /* kermit_power restores the post-signing BFC image before requesting the
     cold transition; this also removes mutable command/IRQ state. */
  restore_bfc();

  vitamips_cache_writeback_all();
  compat_bus_barrier();
  REG32(VITAMIPS_KERMIT_SUSPEND_REQUEST) = 1;
  compat_bus_barrier();
  for (;;) { }
}

static int power_worker(SceSize args, void *argp)
{
  (void)args;
  (void)argp;
  while (g_power_worker_running) {
    if (!g_power_pending) {
      sceKernelSleepThread();
      continue;
    }
    vitamips_mips_power_service();
    /* A transport timeout leaves the suspend latched.  Yield through a
       real wait so lower-priority owners can make progress before retrying. */
    if (g_power_pending)
      sceKernelDelayThread(1000);
  }
  return 0;
}

static int power_worker_start(void *context)
{
  int result;
  (void)context;
  g_power_worker_running = 1;
  /* Recovered directly from kermit_power.elf FUN_00000b34. */
  g_power_thread = sceKernelCreateThread("VitaMipsPowerMain", power_worker,
                                         4, 0x800, 0, 0);
  if (g_power_thread < 0) {
    g_power_worker_running = 0;
    return g_power_thread;
  }
  result = sceKernelStartThread(g_power_thread, 0, 0);
  if (result < 0) {
    sceKernelDeleteThread(g_power_thread);
    g_power_thread = -1;
    g_power_worker_running = 0;
  }
  return result;
}

static void power_worker_stop(void *context)
{
  (void)context;
  if (g_power_thread < 0)
    return;
  g_power_worker_running = 0;
  sceKernelWakeupThread(g_power_thread);
  sceKernelWaitThreadEnd(g_power_thread, 0);
  sceKernelDeleteThread(g_power_thread);
  g_power_thread = -1;
}

/* ThreadMan initializes at priority 10; start immediately after it and stop
   immediately before it during the reverse-order CRT unwind. */
VITAMIPS_DEFINE_MODULE(g_power_module, "power", 11,
                       power_worker_start, power_worker_stop, 0);

int vitamips_mips_power_bootstrap_init(void)
{
  g_power_pending = 0;
  g_power_worker_running = 0;
  g_power_thread = -1;
  return vitamips_register_virtual_interrupt(VITAMIPS_POWER_VIRQ,
                                             power_interrupt);
}
