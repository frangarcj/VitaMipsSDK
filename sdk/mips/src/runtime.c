#include <stdio.h>
#include <stdint.h>

#include <vitamips/mips/runtime.h>
#include <vitamips/mips/kermit_hw.h>
#include <vitamips/mips/kermit_slots.h>
#include <vitamips/mips/time.h>

#include "power_internal.h"

#define REG32(address) (*(volatile uint32_t *)(address))
#define MAX_VIRTUAL_HANDLERS 14u

typedef struct VitaMipsInterruptSlot {
  uint32_t flag;
  uint32_t pad;
} VitaMipsInterruptSlot;

typedef struct VitaMipsCommandSlot {
  uint32_t command;
  uint32_t request;
} VitaMipsCommandSlot;

typedef struct VitaMipsResponseSlot {
  uint64_t value;
  int32_t semaphore_id;
  int32_t unknown_0c;
  uint32_t response_addr;
  uint32_t padding_14;
  uint64_t unknown_18;
} VitaMipsResponseSlot;

_Static_assert(sizeof(VitaMipsResponseSlot) == 0x20,
               "Kermit response slot ABI");

static volatile VitaMipsShared *g_shared =
    (volatile VitaMipsShared *)VITAMIPS_SHARED_ADDR;
static uint32_t g_timeout_spins = VITAMIPS_MIPS_DEFAULT_TIMEOUT;
static VitaMipsVirtualInterruptHandler
    g_virtual_handlers[MAX_VIRTUAL_HANDLERS];
static volatile uint64_t *g_response_target[VITAMIPS_NUM_CHANNELS];
static volatile uint32_t g_response_armed[VITAMIPS_NUM_CHANNELS];
static volatile VitaMipsKermitTrace *const g_trace =
    (volatile VitaMipsKermitTrace *)VITAMIPS_KERMIT_TRACE_ADDR;

extern void mips_interrupt_entry(void);

void vitamips_cache_invalidate_instruction_all(void)
{
  __asm__ volatile ("\
    .word 0x40088000; .word 0x24091000; .word 0x7D081240;\
    .word 0x01094804; .word 0x4080E000; .word 0x4080E800;\
    .word 0x00004021; .word 0xBD010000; .word 0xBD030000;\
    .word 0x25080040; .word 0x1509FFFC; .word 0x00000000;" ::: "memory");
}

void vitamips_cache_writeback_all(void)
{
  __asm__ volatile ("\
    .word 0x40088000; .word 0x24090800; .word 0x7D081180;\
    .word 0x01094804; .word 0x00004021; .word 0xBD140000;\
    .word 0xBD140000; .word 0x25080040; .word 0x1509FFFC;\
    .word 0x00000000; .word 0x0000000F; .word 0x00000000;" ::: "memory");
}

/* Sony's sysmem/start.S uses 64-byte Allegrex lines and cache operations 0x1a
   (writeback) and 0x1b (writeback/invalidate). */
void vitamips_cache_writeback_range(const void *address, uint32_t size)
{
  uintptr_t current;
  uintptr_t end;
  if (size == 0u)
    return;
  if (size >= 0x10000u) {
    vitamips_cache_writeback_all();
    return;
  }
  current = (uintptr_t)address & ~(uintptr_t)63u;
  end = ((uintptr_t)address + size + 63u) & ~(uintptr_t)63u;
  do {
    __asm__ volatile ("cache 0x1a, 0(%0)" :: "r"(current) : "memory");
    current += 64u;
  } while (current != end);
  __asm__ volatile ("sync" ::: "memory");
}

void vitamips_cache_writeback_invalidate_range(const void *address,
                                               uint32_t size)
{
  uintptr_t current;
  uintptr_t end;
  if (size == 0u)
    return;
  if (size >= 0x10000u) {
    vitamips_cache_writeback_all();
    return;
  }
  current = (uintptr_t)address & ~(uintptr_t)63u;
  end = ((uintptr_t)address + size + 63u) & ~(uintptr_t)63u;
  do {
    __asm__ volatile ("cache 0x1b, 0(%0)" :: "r"(current) : "memory");
    current += 64u;
  } while (current != end);
  __asm__ volatile ("sync" ::: "memory");
}

static uint32_t suspend_interrupts(void)
{
  uint32_t state;
  __asm__ volatile ("mfic %0, $0" : "=r"(state));
  __asm__ volatile ("mtic $0, $0; sync" ::: "memory");
  return state;
}

static void resume_interrupts(uint32_t state)
{
  __asm__ volatile ("sync; mtic %0, $0; sync" :: "r"(state) : "memory");
}

/*
 * Keep the BC300050 edge in a distinct call, as it is in Sony's Kermit
 * producer.  Besides preventing surrounding slot/trace stores from being
 * scheduled into the interrupt-disabled MMIO sequence, this preserves the
 * ordering that has been observed to reach the ARM consumer on hardware.
 */
static __attribute__((noinline)) void
raise_compat_interrupt(uint32_t bits, volatile VitaMipsKermitTrace *trace)
{
  uint32_t state = suspend_interrupts();
  uint32_t old = REG32(0xBC300050);
  uint32_t readback;
  if (trace)
    trace->raise_before = old;
  REG32(0xBC300050) = old & ~bits;
  readback = REG32(0xBC300050);
  if (trace)
    trace->raise_cleared = readback;
  REG32(0xBC300050) = old | bits;
  readback = REG32(0xBC300050);
  if (trace)
    trace->raise_set = readback;
  resume_interrupts(state);
}

static void wait_compat_ready(volatile VitaMipsKermitTrace *trace)
{
  __asm__ volatile ("sync" ::: "memory");
  if (trace)
    trace->bus_before = REG32(0xBD000000);
  REG32(0xBD000004) = 0xf;
  while (REG32(0xBD000004) != 0) { }
  if (trace)
    trace->bus_command_after = REG32(0xBD000004);
  while (REG32(0xBD000000) != 0xf) { }
  if (trace)
    trace->bus_after = REG32(0xBD000000);
}

static void handle_virtual_interrupts(uint16_t bits)
{
  volatile VitaMipsInterruptSlot *slots =
      (volatile VitaMipsInterruptSlot *)0xBFC008C0;
  uint32_t i;
  for (i = 0; i < 16u; i++) {
    if (bits & (1u << i)) {
      if (i < MAX_VIRTUAL_HANDLERS && g_virtual_handlers[i])
        g_virtual_handlers[i]();
      slots[i].flag = 0;
    }
  }
}

void mips_interrupt_dispatch(void)
{
  volatile VitaMipsResponseSlot *responses =
      (volatile VitaMipsResponseSlot *)0xBFC00840;
  uint32_t bits;
  uint32_t i;

  g_shared->interrupt_count++;
  bits = REG32(0xBC300030) & ~0x4002u;
  REG32(0xBC300030) = bits;
  __asm__ volatile ("sync" ::: "memory");
  g_shared->dbg_last_pending = bits;

  if (bits >> 16)
    handle_virtual_interrupts((uint16_t)(bits >> 16));
  for (i = 0; i < VITAMIPS_NUM_CHANNELS; i++) {
    if (bits & (1u << (i + 7u))) {
      if (vitamips_kermit_claim_response(&g_response_armed[i])) {
        g_trace->reserved = responses[i].response_addr;
        if (g_response_target[i])
          *g_response_target[i] = responses[i].value;
        __asm__ volatile ("sync" ::: "memory");
        g_shared->dbg_response_seen[i]++;
        /* sceKernelSignalSema succeeds once for Sony's max-count-one response
           semaphore, then the handler returns this bit to Compat. The armed
           latch gives bare-metal the same one-ACK-per-request behaviour. */
        raise_compat_interrupt(vitamips_kermit_response_bit(i), 0);
      }
    }
  }
}

extern uint32_t vitamips_mmu_recover_exception(uint32_t cause, uint32_t epc,
                                               uint32_t bad_vaddr,
                                               uint32_t status);

uint32_t vitamips_exception_ra;
uint32_t vitamips_exception_sp;
uint32_t vitamips_exception_frame;

uint32_t mips_exception_dispatch(uint32_t cause, uint32_t epc,
                                 uint32_t bad_vaddr, uint32_t status)
{
  uint32_t count = g_shared->exception_count;
  uint32_t resume_epc = vitamips_mmu_recover_exception(
      cause, epc, bad_vaddr, status);
  if (resume_epc != 0u)
    return resume_epc;
  if (count == 0u) {
    g_shared->exception_cause = cause;
    g_shared->exception_epc = epc;
    g_shared->exception_bad_vaddr = bad_vaddr;
    g_shared->exception_status = status;
    g_shared->last_error = (int32_t)(VITAMIPS_EXCEPTION_STAGE_BASE |
        vitamips_exception_code(cause));
    __asm__ volatile ("sync" ::: "memory");
    /* The log ring is plain memory, safe from exception context. Print
       the interrupted call context: who jumped to the faulting pc, and
       the top of its stack. */
    printf("[exc] ra=%08x sp=%08x\n", (unsigned)vitamips_exception_ra,
           (unsigned)vitamips_exception_sp);
    {
      /* Saved trap frame: at,v0,v1,a0-a3,t0-t9 at 0..64, ra at 68. The
         register that held the wild jump target is still in here. */
      const uint32_t *f =
          (const uint32_t *)(uintptr_t)vitamips_exception_frame;
      printf("[exc] at=%08x v0=%08x v1=%08x a0=%08x a1=%08x a2=%08x "
             "a3=%08x\n", (unsigned)f[0], (unsigned)f[1], (unsigned)f[2],
             (unsigned)f[3], (unsigned)f[4], (unsigned)f[5],
             (unsigned)f[6]);
      printf("[exc] t0=%08x t1=%08x t2=%08x t3=%08x t4=%08x t5=%08x "
             "t6=%08x t7=%08x t8=%08x t9=%08x\n", (unsigned)f[7],
             (unsigned)f[8], (unsigned)f[9], (unsigned)f[10],
             (unsigned)f[11], (unsigned)f[12], (unsigned)f[13],
             (unsigned)f[14], (unsigned)f[15], (unsigned)f[16]);
    }
    if (vitamips_exception_sp >= 0x88000000u &&
        vitamips_exception_sp < 0x8c000000u) {
      const uint32_t *words =
          (const uint32_t *)(uintptr_t)vitamips_exception_sp;
      uint32_t i;
      for (i = 0; i < 24u; i += 4u)
        printf("[exc] stk+%02x: %08x %08x %08x %08x\n", (unsigned)(i * 4u),
               (unsigned)words[i], (unsigned)words[i + 1u],
               (unsigned)words[i + 2u], (unsigned)words[i + 3u]);
    }
    {
      /* Crash record for the ARM-side crash screen. */
      volatile VitaMipsCrashRecord *record =
          (volatile VitaMipsCrashRecord *)VITAMIPS_CRASH_ADDR;
      const uint32_t *f =
          (const uint32_t *)(uintptr_t)vitamips_exception_frame;
      uint32_t i;
      record->ra = vitamips_exception_ra;
      record->sp = vitamips_exception_sp;
      for (i = 0; i < 17u; i++)
        record->regs[i] = f[i];
      if (vitamips_exception_sp >= 0x88000000u &&
          vitamips_exception_sp < 0x8c000000u) {
        const uint32_t *words =
            (const uint32_t *)(uintptr_t)vitamips_exception_sp;
        for (i = 0; i < VITAMIPS_CRASH_STACK_WORDS; i++)
          record->stack[i] = words[i];
      } else {
        for (i = 0; i < VITAMIPS_CRASH_STACK_WORDS; i++)
          record->stack[i] = 0u;
      }
      __asm__ volatile ("sync" ::: "memory");
      record->valid = 1u;
    }
  }
  g_shared->exception_count = count + 1u;
  __asm__ volatile ("sync" ::: "memory");
  return 0u;
}

static void init_compat_interrupts(void)
{
  REG32(0xBC300040) = 0xffffffffu;
  REG32(0xBC300044) = 0;
  REG32(0xBC300048) = 0xffffffffu;
  REG32(0xBC30004C) = 0;
  REG32(0xBC300050) = 0;
  REG32(0xBC300038) = (REG32(0xBC300038) & 0x4002u) | 0xffff07f0u;
}

static void install_interrupt_vector(void)
{
  uint32_t status;
  g_shared->last_error = 30;
  /* sceKernelEnableIntr(31)/sub_10A8 preserves every interrupt already present
     in interruptman's enabled table.  Preserve the inherited hardware mask
     and add only Kermit plus the system bits that sub_10A8 always forces. */
  REG32(VITAMIPS_INTC_ENABLE0_ADDR) |= VITAMIPS_INTC_KERMIT_REQUIRED;
  __asm__ volatile ("sync" ::: "memory");
  g_shared->last_error = 31;
  __asm__ volatile ("mtc0 %0, $25; sync" :: "r"(mips_interrupt_entry));
  g_shared->last_error = 34;
  __asm__ volatile ("mfc0 %0, $12" : "=r"(status));
  status = (status | 0xff01u) & ~2u;
  __asm__ volatile ("mtc0 %0, $12; sync" :: "r"(status) : "memory");
  status = 1;
  __asm__ volatile ("mtic %0, $0; sync" :: "r"(status) : "memory");
  g_shared->last_error = 35;
}

static void special_request(void)
{
  static const uint8_t bytes[0x40] = {
    0x59,0xAD,0x29,0xD3,0xE6,0x62,0x79,0xF1,
    0xAF,0x53,0x2C,0x62,0x79,0x92,0xDE,0xCB,
    0x56,0xA8,0xB9,0x9C,0x68,0xA5,0x09,0x58,
    0x18,0xF3,0x52,0xDC,0x9B,0xC7,0xFB,0x8F,
    0x3D,0x43,0x70,0x7D,0x2F,0xBB,0x72,0x3C,
    0x12,0x36,0x0C,0x8E,0x81,0xBE,0x03,0x1E,
    0x01,0x2F,0x20,0xD2,0x68,0xDA,0x7C,0xCD,
    0x20,0x21,0xD5,0x56,0x0F,0xE6,0x27,0x02
  };
  volatile uint8_t *mailbox = (volatile uint8_t *)0xBFC00FC0;
  uint32_t i;
  for (i = 0; i < sizeof(bytes); i++)
    mailbox[i] = bytes[i];
  __asm__ volatile ("sync" ::: "memory");
  REG32(0xABD78000) = 1;
  while (REG32(0xABD78000) != 2) { }
  REG32(0xABD78000) = 3;
  while (REG32(0xABD78000) != 0) { }
  for (i = 0; i < sizeof(bytes); i++)
    mailbox[i] = 0;
  __asm__ volatile ("sync" ::: "memory");
}

volatile VitaMipsShared *vitamips_mips_shared(void)
{
  return g_shared;
}

int vitamips_register_virtual_interrupt(
    uint32_t code, VitaMipsVirtualInterruptHandler handler)
{
  if (code >= MAX_VIRTUAL_HANDLERS)
    return VITAMIPS_MIPS_ERR_ARGUMENT;
  g_virtual_handlers[code] = handler;
  return VITAMIPS_MIPS_OK;
}

int vitamips_raise_virtual_interrupt(uint32_t code)
{
  if (code >= 32u)
    return VITAMIPS_MIPS_ERR_ARGUMENT;
  wait_compat_ready(0);
  REG32(0xBC300038) |= 1u << code;
  raise_compat_interrupt(1u << code, 0);
  return VITAMIPS_MIPS_OK;
}

/* Owns per-channel slot storage/state (idle/owned) and per-channel drain
   hooks; see kermit_slots.h. A channel with a begun-but-unfinished request
   is owned for everyone else: the owner of an async request (the GE submit
   pipeline) registers a hook so an unrelated service landing on the shared
   channel drains it - observing the in-flight response and releasing the
   channel - before a single byte of the new request touches the slot,
   instead of aliasing the in-flight request or failing with BUSY. */
static VitaMipsKermitSlots g_kermit_slots;

/* Async split state: the completion snapshot captured when the request was
   raised, consumed by the matching finish. */
static uint32_t g_pending_completion[VITAMIPS_NUM_CHANNELS];
/* A suspend drain may observe a response on behalf of its owning thread.
   Keep that completion consumable: the owner's later finish() must succeed
   without touching the channel slot a second time. */
static uint8_t g_suspend_completed[VITAMIPS_NUM_CHANNELS];

static int finish_owned_request(uint32_t channel, int defer_to_owner)
{
  uint32_t request_bit = vitamips_kermit_request_bit(channel);
  uint32_t spin;

  g_trace->phase = VITAMIPS_KERMIT_TRACE_WAIT_RESPONSE;
  for (spin = 0;
       g_shared->dbg_response_seen[channel] == g_pending_completion[channel];
       spin++) {
    if (spin > g_timeout_spins) {
      /* A normal caller abandons a timed-out request so the channel can be
         reused.  Suspend is different: dropping the ownership would make a
         later retry observe a false idle state and freeze with an ARM
         handler still in flight.  Preserve the request and response target;
         the power worker will retry while Compat is still runnable. */
      if (defer_to_owner) {
        g_trace->timeouts++;
        g_trace->phase = VITAMIPS_KERMIT_TRACE_TIMEOUT;
        return VITAMIPS_MIPS_ERR_TIMEOUT;
      }
      REG32(0xBC300050) &= ~request_bit;
      g_response_armed[channel] = 0u;
      g_response_target[channel] = 0;
      g_trace->timeouts++;
      g_trace->phase = VITAMIPS_KERMIT_TRACE_TIMEOUT;
      vitamips_kermit_slots_mark_idle(&g_kermit_slots, channel);
      return VITAMIPS_MIPS_ERR_TIMEOUT;
    }
    __asm__ volatile ("nop");
  }
  __asm__ volatile ("sync" ::: "memory");
  g_response_target[channel] = 0;
  REG32(0xBC300050) &= ~request_bit;
  g_trace->responses++;
  g_trace->phase = VITAMIPS_KERMIT_TRACE_COMPLETE;
  vitamips_kermit_slots_mark_idle(&g_kermit_slots, channel);
  if (defer_to_owner)
    g_suspend_completed[channel] = 1u;
  return VITAMIPS_MIPS_OK;
}

int vitamips_kermit_request_begin(uint32_t mode, uint32_t command,
                                  uint32_t channel,
                                  volatile VitaMipsKermitRequest *request,
                                  uint64_t *response)
{
  volatile VitaMipsCommandSlot *commands =
      (volatile VitaMipsCommandSlot *)0xBFC00800;
  volatile VitaMipsKermitRequest *slot;
  uint32_t request_bit;
  uint32_t spin;

  if (mode >= VITAMIPS_NUM_MODES || channel >= VITAMIPS_NUM_CHANNELS ||
      request == 0 || response == 0)
    return VITAMIPS_MIPS_ERR_ARGUMENT;
  /* sceKermitRequest holds sceKernelPowerLock in Sony's driver.  Once the
     power VIRQ is pending, kermit_power prevents another request from
     extending the drain forever.  Reject before touching the stable slot;
     callers may retry normally after the cold resume. */
  if (vitamips_mips_power_is_pending() || g_suspend_completed[channel])
    return VITAMIPS_MIPS_ERR_BUSY;

  /* Fill in the wire fields on the caller's private staging request before
     it is copied: the copy that lands in the shared slot must already be
     complete, never partially built in place there. */
  request->command = command;
  request->semaphore_id = -1;
  request->response_addr = (uint32_t)response;

  /* Publishing drains any in-flight owner on this channel first (per-channel
     hook) and only then copies `request` into the channel's own stable
     slot; a still-owned channel with nothing able to drain it is reported
     as BUSY without touching the slot. */
  slot = vitamips_kermit_slots_publish(&g_kermit_slots, channel, request);
  if (!slot)
    return VITAMIPS_MIPS_ERR_BUSY;

  g_trace->sequence++;
  g_trace->phase = VITAMIPS_KERMIT_TRACE_WAIT_ARM;
  for (spin = 0; !g_shared->arm_ready; spin++) {
    if (spin > g_timeout_spins * 64u) {
      vitamips_kermit_slots_mark_idle(&g_kermit_slots, channel);
      return VITAMIPS_MIPS_ERR_TIMEOUT;
    }
    __asm__ volatile ("nop");
  }

  request_bit = vitamips_kermit_request_bit(channel);
  g_pending_completion[channel] = g_shared->dbg_response_seen[channel];
  g_response_target[channel] = response;
  commands[channel].command = (mode << 16) | (uint16_t)command;
  commands[channel].request = (uint32_t)slot;
  g_trace->mode_command = commands[channel].command;
  g_trace->request_addr = commands[channel].request;
  g_trace->request_bit = request_bit;
  g_trace->phase = VITAMIPS_KERMIT_TRACE_SLOT_READY;
  vitamips_cache_writeback_invalidate_range(
      (const void *)slot, sizeof(*slot));
  g_trace->phase = VITAMIPS_KERMIT_TRACE_WAIT_BUS;
  wait_compat_ready(g_trace);
  g_response_armed[channel] = 1u;
  __asm__ volatile ("sync" ::: "memory");
  raise_compat_interrupt(request_bit, g_trace);
  g_trace->phase = VITAMIPS_KERMIT_TRACE_RAISED;
  __asm__ volatile ("sync" ::: "memory");
  return VITAMIPS_MIPS_OK;
}

/* Nonzero once the begun request's response has landed: finish will not
   block. */
int vitamips_kermit_request_poll(uint32_t channel)
{
  if (channel >= VITAMIPS_NUM_CHANNELS ||
      !vitamips_kermit_slots_is_owned(&g_kermit_slots, channel))
    return 1;
  return g_shared->dbg_response_seen[channel] !=
         g_pending_completion[channel];
}

int vitamips_kermit_request_finish(uint32_t channel)
{
  if (channel >= VITAMIPS_NUM_CHANNELS)
    return VITAMIPS_MIPS_ERR_ARGUMENT;
  if (!vitamips_kermit_slots_is_owned(&g_kermit_slots, channel)) {
    if (g_suspend_completed[channel]) {
      g_suspend_completed[channel] = 0u;
      return VITAMIPS_MIPS_OK;
    }
    return VITAMIPS_MIPS_ERR_ARGUMENT;
  }
  return finish_owned_request(channel, 0);
}

int vitamips_kermit_quiesce_for_suspend(void)
{
  uint32_t channel;
  int result = VITAMIPS_MIPS_OK;

  /* The ARM consumers remain live until Compat has both halves of the
     suspend handshake.  Drain centrally instead of waiting for the guest
     owner to run again: gpSP can have an async GE list outstanding while
     its main thread is already in a vblank wait. */
  for (channel = 0; channel < VITAMIPS_NUM_CHANNELS; channel++) {
    int channel_result;
    if (!vitamips_kermit_slots_is_owned(&g_kermit_slots, channel))
      continue;
    channel_result = finish_owned_request(channel, 1);
    if (channel_result != VITAMIPS_MIPS_OK)
      result = channel_result;
  }
  return result;
}

void vitamips_kermit_set_drain_hook(uint32_t channel, void (*hook)(void))
{
  vitamips_kermit_slots_set_drain_hook(&g_kermit_slots, channel, hook);
}

int vitamips_kermit_request(uint32_t mode, uint32_t command, uint32_t channel,
                            volatile VitaMipsKermitRequest *request,
                            uint64_t *response)
{
  /* Draining a busy channel now happens inside begin() (via slot publish),
     so a single attempt already reflects the drained state. */
  int result = vitamips_kermit_request_begin(mode, command, channel, request,
                                             response);
  if (result != VITAMIPS_MIPS_OK)
    return result;
  return vitamips_kermit_request_finish(channel);
}


int vitamips_mips_init(const VitaMipsMipsConfig *config)
{
  uint32_t i;
  if (config) {
    if (config->shared)
      g_shared = config->shared;
    if (config->timeout_spins)
      g_timeout_spins = config->timeout_spins;
  }

  /* Keep the PCBC bootstrap byte-for-byte ordered like Sony's loader and the
     original VitaMips payload: configure the boot hardware, acknowledge the
     special request, and only then initialize application-owned CDRAM.  The
     libc extraction accidentally moved this handshake after the shared ABI
     writes; that ordering has no firmware evidence and coincided with an
     observed sceCompatWaitSpecialRequest failure. */
  REG32(0xBC000000) = 0xccccccccu;
  REG32(0xBC000004) = 0xccccccccu;
  REG32(0xBC000008) = 0xccccccccu;
  REG32(0xBC00000c) = 0xccccccccu;
  REG32(0xBC000030) = 0;
  REG32(0xBC000034) = 0;
  REG32(0xBC000038) = 0;
  REG32(0xBC00003c) = 0;
  REG32(0xBC000040) = 0;
  REG32(0xBC000044) &= 0xffffff9fu;
  REG32(0xBC100040) |= 2u;
  __asm__ volatile ("sync" ::: "memory");
  REG32(0xBC100050) |= 0x4080u;
  special_request();

  g_trace->magic = VITAMIPS_KERMIT_TRACE_MAGIC;
  g_trace->version = VITAMIPS_KERMIT_TRACE_VERSION;
  g_trace->sequence = 0;
  g_trace->phase = VITAMIPS_KERMIT_TRACE_IDLE;
  g_trace->mode_command = 0;
  g_trace->request_addr = 0;
  g_trace->request_bit = 0;
  g_trace->bus_before = 0;
  g_trace->bus_command_after = 0;
  g_trace->bus_after = 0;
  g_trace->raise_before = 0;
  g_trace->raise_cleared = 0;
  g_trace->raise_set = 0;
  g_trace->timeouts = 0;
  g_trace->responses = 0;
  g_trace->reserved = 0;
  vitamips_time_init();
  for (i = 0; i < MAX_VIRTUAL_HANDLERS; i++)
    g_virtual_handlers[i] = 0;
  for (i = 0; i < VITAMIPS_NUM_CHANNELS; i++) {
    g_response_target[i] = 0;
    g_response_armed[i] = 0;
    g_pending_completion[i] = 0;
    g_suspend_completed[i] = 0;
  }
  vitamips_kermit_slots_init(&g_kermit_slots);
  g_shared->magic = VITAMIPS_RPC_MAGIC;
  g_shared->version = VITAMIPS_RPC_VERSION;
  g_shared->interrupt_count = 0;
  g_shared->dbg_last_pending = 0;
  vitamips_log_init(&g_shared->log);
  g_shared->arm_ready = 0;
  g_shared->monotonic_clock.sequence = 0;
  g_shared->monotonic_clock.microseconds_lo = 0;
  g_shared->monotonic_clock.microseconds_hi = 0;
  g_shared->realtime_clock.sequence = 0;
  g_shared->realtime_clock.microseconds_lo = 0;
  g_shared->realtime_clock.microseconds_hi = 0;
  g_shared->exception_cause = 0;
  g_shared->exception_epc = 0;
  g_shared->exception_bad_vaddr = 0;
  g_shared->exception_status = 0;
  g_shared->exception_count = 0;
  vitamips_display_state()->sequence = 0;
  vitamips_display_state()->framebuffer = 0;
  /* CDRAM survives SceCompat payload generations. Invalidate the ARM-owned
     timing snapshot so the new payload cannot consume the previous run's
     VCount before ARM publishes this generation. */
  vitamips_display_state()->vblank_sequence = 0;
  vitamips_display_state()->vblank_count = 0;
  vitamips_display_state()->vblank_time_lo = 0;
  vitamips_display_state()->vblank_time_hi = 0;
  for (i = 0; i < VITAMIPS_NUM_CHANNELS; i++) {
    g_shared->mips_request[i] = 0;
    g_shared->mips_heartbeat[i] = 0;
    g_shared->dbg_response_seen[i] = 0;
  }
  g_shared->last_error = 1;
  init_compat_interrupts();
  if (vitamips_mips_power_bootstrap_init() < 0)
    return VITAMIPS_MIPS_ERR_ARGUMENT;
  g_shared->last_error = 2;
  install_interrupt_vector();
  g_shared->last_error = 4;
  return VITAMIPS_MIPS_OK;
}
