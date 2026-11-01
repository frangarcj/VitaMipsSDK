#ifndef VITAMIPS_RPC_H
#define VITAMIPS_RPC_H

#include <stdint.h>
#include <vitamips/clock.h>
#include <vitamips/display.h>
#include <vitamips/input.h>
#include <vitamips/lifecycle.h>
#include <vitamips/log.h>

#define VITAMIPS_RPC_MAGIC       0x56525043u
#define VITAMIPS_RPC_VERSION     11u
#define VITAMIPS_EXTRA_MAGIC     0x56584558u
#define VITAMIPS_EXTRA_VERSION   1u
#define VITAMIPS_RPC_DRAW_GXM    1u
#define VITAMIPS_RPC_DRAW_LIST   2u
#define VITAMIPS_RPC_AUDIO_PROBE 0x3E4u
#define VITAMIPS_RPC_ME_EXEC     0xC60u
#define VITAMIPS_RPC_PING        0xE000u
#define VITAMIPS_RPC_EXTRA_DRAW  0xE001u
#define VITAMIPS_RPC_PING_REPLY  0x564D49505350494Eull

/* SceCompat has 16 equivalent mode queues and three physical response slots.
   This array is only the routing policy used by the regression application. */
#define VITAMIPS_NUM_MODES       16u
#define VITAMIPS_NUM_CHANNELS    3u
#define VITAMIPS_CHANNEL_MODES   { 15, 5, 6 }
#define VITAMIPS_CH_MASK         0x1u

#define VITAMIPS_SHARED_ADDR     0xA8000000u
#define VITAMIPS_REQUEST_BASE    0xA8000100u
#define VITAMIPS_REQUEST_STRIDE  0x100u
#define VITAMIPS_KERMIT_TRACE_ADDR 0xA8000400u
#define VITAMIPS_KERMIT_TRACE_MAGIC 0x564B5452u
#define VITAMIPS_KERMIT_TRACE_VERSION 1u
#define VITAMIPS_EXCEPTION_STAGE_BASE 0x200u

enum VitaMipsKermitTracePhase {
  VITAMIPS_KERMIT_TRACE_IDLE = 0,
  VITAMIPS_KERMIT_TRACE_WAIT_ARM,
  VITAMIPS_KERMIT_TRACE_SLOT_READY,
  VITAMIPS_KERMIT_TRACE_WAIT_BUS,
  VITAMIPS_KERMIT_TRACE_RAISED,
  VITAMIPS_KERMIT_TRACE_WAIT_RESPONSE,
  VITAMIPS_KERMIT_TRACE_TIMEOUT,
  VITAMIPS_KERMIT_TRACE_COMPLETE
};

typedef struct VitaMipsKermitTrace {
  volatile uint32_t magic;
  volatile uint32_t version;
  volatile uint32_t sequence;
  volatile uint32_t phase;
  volatile uint32_t mode_command;
  volatile uint32_t request_addr;
  volatile uint32_t request_bit;
  volatile uint32_t bus_before;
  volatile uint32_t bus_command_after;
  volatile uint32_t bus_after;
  volatile uint32_t raise_before;
  volatile uint32_t raise_cleared;
  volatile uint32_t raise_set;
  volatile uint32_t timeouts;
  volatile uint32_t responses;
  volatile uint32_t reserved;
} VitaMipsKermitTrace;

typedef struct VitaMipsShared {
  volatile uint32_t magic;
  volatile uint32_t version;
  volatile int32_t  last_error;
  volatile uint32_t interrupt_count;
  volatile uint32_t dbg_last_pending;
  volatile uint32_t mips_request[VITAMIPS_NUM_CHANNELS];
  volatile uint32_t mips_heartbeat[VITAMIPS_NUM_CHANNELS];
  volatile uint32_t dbg_response_seen[VITAMIPS_NUM_CHANNELS];
  volatile uint32_t wk_requests[VITAMIPS_NUM_CHANNELS];
  volatile uint32_t wk_returns[VITAMIPS_NUM_CHANNELS];
  volatile uint32_t wk_bad[VITAMIPS_NUM_CHANNELS];
  volatile uint32_t wk_getreq_fail[VITAMIPS_NUM_CHANNELS];
  VitaMipsLogRing log;
  volatile uint32_t arm_ready;
  VitaMipsClockSnapshot monotonic_clock;
  VitaMipsClockSnapshot realtime_clock;
  volatile uint32_t extra_bad_magic;
  volatile uint32_t extra_bad_version_size;
  volatile uint32_t extra_bad_packet_seq;
  volatile uint32_t extra_bad_request_seq;
  volatile uint32_t extra_bad_offset_size;
  volatile uint32_t extra_unknown_command;
  volatile int32_t  extra_return_error;
  /* Written by MIPS in field order; exception_count is the commit word. */
  volatile uint32_t exception_cause;
  volatile uint32_t exception_epc;
  volatile uint32_t exception_bad_vaddr;
  volatile uint32_t exception_status;
  volatile uint32_t exception_count;
} VitaMipsShared;

/* The 256-byte VitaMipsShared block is full and abuts the channel-0 request
   at 0xA8000100. The power lifecycle therefore lives in its own shared CDRAM
   slot past the request queues (0x100..0x400) and the Kermit trace
   (0x400). ARM writes it, MIPS reads it. */
/* Crash forensics slot: the MIPS exception dispatcher fills it before
   publishing exception_count (the commit word in VitaMipsShared); the ARM
   renders it as a crash screen. regs order: at,v0,v1,a0-a3,t0-t9. */
#define VITAMIPS_CRASH_OFFSET 0x600u
#define VITAMIPS_CRASH_ADDR (VITAMIPS_SHARED_ADDR + VITAMIPS_CRASH_OFFSET)
#define VITAMIPS_CRASH_STACK_WORDS 24u

typedef struct VitaMipsCrashRecord {
  volatile uint32_t ra;
  volatile uint32_t sp;
  volatile uint32_t regs[17];
  volatile uint32_t stack[VITAMIPS_CRASH_STACK_WORDS];
  volatile uint32_t valid;
} VitaMipsCrashRecord;

/* Latest GE fence the GPU has retired, past the crash record. ARM republishes
   it from the host tick and MIPS reads it uncached, so checking for finished
   lists costs one load instead of a Kermit round trip. */
#define VITAMIPS_GE_RETIRED_OFFSET 0x6c0u
#define VITAMIPS_GE_RETIRED_ADDR \
  (VITAMIPS_SHARED_ADDR + VITAMIPS_GE_RETIRED_OFFSET)

#define VITAMIPS_LIFECYCLE_OFFSET 0x500u
#define VITAMIPS_LIFECYCLE_ADDR   (VITAMIPS_SHARED_ADDR + VITAMIPS_LIFECYCLE_OFFSET)

/* Lifecycle block reached from the shared base (same mapping on both
   sides): ARM passes its VitaMipsShared pointer, MIPS uses the fixed
   uncached address VITAMIPS_LIFECYCLE_ADDR directly. The struct's own
   fields are volatile, so member access stays MIPS-visible even through a
   plain pointer; ARM is the sole writer. */
static inline VitaMipsLifecycle *
vitamips_lifecycle_from_shared(volatile VitaMipsShared *shared)
{
  return (VitaMipsLifecycle *)(void *)((volatile uint8_t *)shared +
                                       VITAMIPS_LIFECYCLE_OFFSET);
}

static inline uint32_t vitamips_exception_code(uint32_t cause)
{
  return (cause >> 2) & 0x1fu;
}

typedef struct VitaMipsKermitRequest {
  uint32_t command;
  int32_t  semaphore_id;
  uint32_t response_addr;
  uint32_t state;
  uint64_t args[14];
} VitaMipsKermitRequest;

/* Second argument of sceCompatReturnValueEx. The 64-bit result is a separate
   third argument; it is not embedded in this descriptor. */
typedef struct VitaMipsKermitReturnParam {
  int32_t semaphore_id;
  uint32_t response_addr;
} VitaMipsKermitReturnParam;

typedef struct VitaMipsExtraDraw {
  uint32_t magic;
  uint16_t version;
  uint16_t size;
  uint32_t sequence;
  uint32_t color;
  int32_t  coords[6];
  uint32_t reserved[6];
} VitaMipsExtraDraw;

_Static_assert(sizeof(VitaMipsKermitRequest) == 0x80,
               "Kermit request must be 0x80 bytes");
_Static_assert(sizeof(VitaMipsKermitReturnParam) == 0x08,
               "Kermit return descriptor must be 8 bytes");
_Static_assert(sizeof(VitaMipsExtraDraw) == 0x40,
               "EXTRA draw packet must be 0x40 bytes");
_Static_assert(sizeof(VitaMipsKermitTrace) == 0x40,
               "Kermit trace must be 0x40 bytes");
_Static_assert(VITAMIPS_CRASH_OFFSET + sizeof(VitaMipsCrashRecord) <=
                   VITAMIPS_GE_RETIRED_OFFSET,
               "GE retired-fence slot overlaps the crash record");
_Static_assert(sizeof(VitaMipsShared) <= 0x100,
               "shared ABI must not overlap channel 0 request");

#endif
