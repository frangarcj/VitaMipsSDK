# Allegrex timer plan

Vita RTC supplies wall-clock time. The ARM monotonic snapshot is a safe clock
source and synchronization epoch, but its current update cadence is about
10 ms and is not a scheduler clock.

CP0 Count was observed static under the current SceCompat environment. Allegrex
also exposes four PSP system timer blocks:

| Timer | Control base | Current count | IRQ |
|---|---:|---:|---:|
| 0 | `0xBC500000` | `0xBC500100` | 15 |
| 1 | `0xBC500010` | `0xBC500110` | 16 |
| 2 | `0xBC500020` | `0xBC500120` | 17 |
| 3 | `0xBC500030` | `0xBC500130` | 18 |

`03-timer-probe` performs read-only snapshots of control, base, prescaler and
current-count registers. No timer is available to the SDK until hardware
evidence shows that SceCompat does not own it.

## Hardware evidence — 2026-07-13

All four timers returned the same stopped state across two snapshots:

```text
control=00000000 base=003fffff numerator=ffffffff denominator=ffffffff
current=000000 -> 000000 (STATIC)
```

The sample exited normally and did not write timer registers. This proves that
none of the system timers is a free-running clock after SceCompat startup. The
reset-like state is consistent with an unallocated timer, but availability
cannot be claimed until a controlled save/configure/measure/restore experiment
succeeds.

If a timer is available, the next implementation step is:

1. save timer 0 state, configure it without IRQ, measure it against the ARM
   monotonic clock, then restore every register;
2. repeat only if timer 0 demonstrably counts without disturbing SceCompat;
3. add compare IRQ routing to the MIPS exception dispatcher;
4. extend the 22-bit counter to a monotonic 64-bit clock;
5. reserve a separate timer only if a scheduler genuinely needs a periodic IRQ.

Guest PSX timers remain driven by emulated CPU-cycle accounting. A host timer
may pace execution or wake a scheduler, but must not replace deterministic
guest timing.
