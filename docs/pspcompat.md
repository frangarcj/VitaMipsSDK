# PSPSDK source compatibility

VitaMipsSDK compiles against the PSPSDK headers but provides its own symbols.
It never links PSP kernel libraries or import stubs. Unsupported functions are
intentionally absent so that they fail at link time.

No exact PSPSDK revision is pinned during bring-up. Wire layouts and implemented
behavior remain covered by tests; a supported toolchain range can be declared
when compatibility requires it.

## Current API matrix

| API | Status | VitaMips behavior |
|---|---|---|
| `pspDebugScreenInit` | adapted | Initializes MIPS cursor and ARM log backend |
| `pspDebugScreenPrintf` | adapted | Formats in MIPS Newlib and streams to ARM |
| `pspDebugScreenPrintData/Puts` | adapted | Streams bytes without sharing `FILE` state |
| cursor getters/setter | compatible | MIPS-local cursor state |
| `pspDebugScreenClear` | adapted | Resets cursor; no VRAM clear yet |
| `sceKernelExitGame` | adapted | Runs fini/module stop and exits the payload |
| `sceKernelDelayThread` | adapted | Waits at least the requested microseconds |
| `sceKernelDelayThreadCB` | adapted | Same as delay; callbacks unavailable |
| `sceCtrlSetSamplingCycle` | compatible subset | 0 selects ~VBlank; accepts Sony's 5555–20000 us range |
| `sceCtrlSetSamplingMode` | compatible | Digital centers axes; analog exposes both Vita sticks |
| `sceCtrlPeekBufferPositive` | adapted | Returns the latest stable SceCompat mailbox sample |
| `sceCtrlReadBufferPositive` | adapted | Waits for a new mailbox timestamp; no MIPS→ARM RPC |

Delay currently busy-waits on the ARM monotonic snapshot because Allegrex has
no scheduler and its hardware timers remain stopped. It blocks the sole MIPS
execution context and has roughly the snapshot publication granularity. This
is source-compatible but not yet equivalent to Sony ThreadMan scheduling.

Capability macros are published by
`<vitamips/mips/capabilities.h>` so applications can distinguish adaptations
without probing symbols at runtime.

ARM converts Vita input into `SceCtrlDataPsp` and publishes it with
`sceCompatWriteSharedCtrl`. MIPS uses Sony's 16-byte shared-SRAM mailbox and
commit word, rather than a private CDRAM seqlock. The current implementation
still stores only one latest sample rather than Sony's 64-entry MIPS-side
history. Therefore `Peek/Read` return one record even when a larger count is
requested. Vita L1/R1 map to PSP L/R triggers; face buttons, D-pad, Start,
Select, L3/R3 and both sticks are mapped explicitly. Timestamps retain the low
32 bits supplied by the Vita controller API.

`sceCtrlSetSamplingCycle` currently validates and stores the PSP setting on
MIPS, but the reduced latest-sample implementation does not yet use it to build
history at that cadence. Full ring and wakeup semantics remain a declared gap.

## Module lifecycle

Linked VitaMips modules expose descriptors placed in `.vitamips.modules`.
Before `main`, the CRT:

1. initializes the MIPS runtime and Kermit;
2. starts modules by ascending priority;
3. rolls back already-started modules if a later start fails;
4. runs ELF preinit/init arrays;
5. enters `main`.

Normal return or `sceKernelExitGame` runs fini arrays and module stops in reverse
order. This models Sony `module_start/module_stop` without relying on C
constructors for service ownership. A module whose own `start` returns an error
must release any resources it acquired before returning; the runtime rolls back
only modules whose `start` completed successfully.
