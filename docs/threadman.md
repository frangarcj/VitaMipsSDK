# Cooperative Allegrex ThreadMan

VitaMips provides a real MIPS scheduler rather than running audio callbacks
from VBlank, an ARM thread or a Kermit interrupt. It is deliberately
cooperative: a context switch occurs when a thread yields, delays, sleeps,
waits for another thread or enters a blocking VitaMips service.

## Implemented surface

- create, start, exit, exit-delete and delete;
- current ID/priority, priority change and ready-queue yield;
- microsecond delay and CB alias;
- sleep/wakeup and CB alias;
- wait-for-thread-end and exit status;
- PSP-style copied start arguments, independent heap stacks and dormant
  restart semantics.

The context switch preserves `s0..s7`, `fp`, `sp`, `gp`, `ra`, scalar FPU
`f20..f31` and FCSR. The CRT enables CU1/CU2 before modules start. The linked
module order starts ThreadMan at priority 10 and audio at priority 20, and
stops them in reverse order.

## Deliberate limits

- no timer preemption or timeslicing;
- no PSP callback objects/delivery yet; CB waits currently alias normal waits;
- no semaphores, event flags, mutexes or message pipes on MIPS yet;
- no complete VFPU register-bank save, despite accepting thread attribute
  metadata;
- Newlib locks remain sufficient only because switches happen at explicit
  VitaMips scheduling points, never asynchronously inside libc.

Kermit requests are never issued from an IRQ handler. A future preemptive
scheduler must first add full VFPU ownership and real Newlib per-thread state
and locks.

## Regression evidence

`12-threadman` runs two priority-24 workers on separate stacks, delays both,
checks scalar floating-point preservation and waits for their exit. Vita
reported `events=1,2,11,12 count=4 PASS` with zero Kermit requests. The build
also disassembles every linked context switch and requires the scalar FPU save,
restore and FCSR restore instructions.
