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
| `pspDebugScreenInit` | adapted | Initializes a 480x272 CDRAM framebuffer and PSP display state |
| `pspDebugScreenPrintf` | adapted | Rasterizes the PSPSDK font and mirrors text to the ARM log |
| `pspDebugScreenPrintData/Puts` | adapted | Draws pixels and streams bytes without sharing `FILE` state |
| cursor getters/setter | compatible | MIPS-local cursor state |
| `pspDebugScreenClear` | compatible subset | Clears pixels and resets the cursor |
| `sceDisplaySet/GetMode` | compatible subset | LCD 480x272 mode |
| `sceDisplaySet/GetFrameBuf` | adapted | Publishes a CDRAM framebuffer to the ARM scaler |
| `sceDisplayGetVcount` | adapted | Exposes the real Vita display VBlank counter |
| `sceDisplayWaitVblank*` | adapted | Busy-waits for ARM-published VBlank; CB aliases have no callbacks |
| `sceDisplayGet*Hcount` | adapted | Derives Sony's 286-line phase from the Vita VBlank timestamp |
| `sceDisplayIsVblank/GetVblankRest/IsVsync` | adapted | Uses Sony's 14-line VBlank interval |
| `vitamipsDisplaySetFrameBuf` | native extension | Opt-in 960x544 surface without the 2x scaling pass |
| `sceKernelExitGame` | adapted | Runs fini/module stop and exits the payload |
| `sceKernelDcacheWriteback*` | compatible range/adapted all | Sony 64-byte range operations (`cache 0x1a/0x1b`); large/full operations conservatively flush the complete L1 |
| ThreadMan create/start/exit/delete/wait | compatible cooperative subset | Separate MIPS stacks and priority scheduling |
| ThreadMan delay/sleep/wakeup/yield | compatible cooperative subset | Blocking waits schedule another ready context |
| `sceKernelDelayThreadCB` and other CB aliases | adapted | Same wait semantics; PSP callback objects are not implemented |
| `sceCtrlSetSamplingCycle` | compatible subset | 0 selects ~VBlank; accepts Sony's 5555–20000 us range |
| `sceCtrlSetSamplingMode` | compatible | Digital centers axes; analog exposes both Vita sticks |
| `sceCtrlPeekBufferPositive` | adapted | Returns the latest stable SceCompat mailbox sample |
| `sceCtrlReadBufferPositive` | adapted | Waits for a new mailbox timestamp; no MIPS→ARM RPC |
| `sceIoOpen/Close/Read/Write/Lseek` | compatible synchronous subset | Sony mode-3 MSFS with opaque Vita-owned handles |
| `sceIoMkdir/Rmdir/Rename/Remove` | compatible synchronous subset | Sony command IDs with confined or trusted ARM path policy |
| `sceIoGetstat` | compatible synchronous subset | Explicit 0x58 wire stat converted between Vita and PSP types |
| `sceIoDopen/Dread/Dclose` | compatible synchronous subset | 0x160 wire dirent; native ARM private pointer is never exposed |
| `sceIoChstat` | compatible synchronous subset | Sony C5D stat input and change-bit mask translated to Vita |
| `sceIoChdir` | adapted | ARM validates the directory; MIPS owns cwd and qualifies relative paths |
| `sceIoDevctl` | compatible command subset | C60 and Sony's normalized 20-byte result for capacity command `0x02425818` |
| `sceIoIoctl` | compatible command subset | C6F; only reversed MSFS command `0x02415050` is admitted |
| `sceIo*Async`, `Wait/Poll/GetAsyncStat` | adapted | Runs synchronously and stores an immediately observable completion result |
| `sceAudioChReserve/Release` | compatible output subset | Eight logical mono/stereo channels and PSP size validation |
| `sceAudioOutput*` and panned variants | adapted | Allegrex coalesces active channels into stereo chunks; ARM emits native 64-frame blocks |
| channel length/config/volume/rest | compatible output subset | MIPS-owned channel state and pending-frame count |
| `sceAudioSRC*`, `sceAudioOutput2*` | adapted | Sony `0x3E4` envelope plus ARM streaming resampling to 44.1 kHz |
| `pspaudiolib` | compatible subset | Original four-thread/double-buffer callback topology on VitaMips ThreadMan |

Delay uses the ARM monotonic snapshot as its clock source but now blocks only
the calling cooperative context. The scheduler has no timer preemption, PSP
callback objects or full VFPU context switching; see `threadman.md`.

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

## Filesystem

The synchronous file subset uses PSPSDK declarations and Sony's mode-3 command
numbers. Newlib `FILE` state remains local to MIPS; `fopen`, `fwrite`, `fread`
and `fclose` reach the same primitive client as `sceIo*`. The hardware
regression creates a directory, writes and reads 16,641 bytes through multiple
`0x4000` requests, renames and removes the file, then removes the directory.

Device control remains an allowlisted surface. `sceIoDevctl` implements the
reversed capacity command and `sceIoIoctl` forwards only the concrete MSFS
command seen in Sony's producer; every unknown command is rejected instead of
being granted generic access to Vita devices. `C63` is issued lazily before
file work and module fini issues `C6E`.

Path-based Newlib `stat()` and descriptor `_fstat()` are implemented. Because
Sony's `C69` addresses a path, MIPS records the canonical path for every open
handle and updates it after rename. This preserves normal behavior but cannot
model statting an unlinked-yet-open file exactly.

The asynchronous family is an immediate-completion adaptation: it performs the
synchronous request first, then exposes its result through
`Wait/Poll/GetAsyncStat`. There is no background overlap, priority scheduling or
callback delivery until the MIPS runtime gains a scheduler. See
`kermit-msfs.md`.

## Audio

The output stack keeps Sony's mode 5/channel 1/command `0x3E4` envelope. Eight
logical PSP channels own copied buffers on MIPS and are mixed with panning and
clipping into final stereo blocks. `pspaudiolib` retains PSPSDK's four callback
threads and double buffers; those threads block in the mixer rather than being
called from VBlank or an interrupt.

ARM copies every accepted block into Sony's eight-entry queue before returning
from Kermit. A separate Vita thread performs streaming linear resampling for
the frequencies accepted by `sceAudioSRCChReserve` and feeds a fixed stereo,
44.1-kHz, 64-frame BGM port. Hardware regressions cover sustained PCM,
concurrent callbacks, panning, a non-aligned 257-frame 22.05-kHz SRC buffer and
Output2. Microphone/input and system audio routing are separate, unimplemented
services rather than part of this output claim. See `kermit-audio.md`.

## Display and debug screen

The default debug framebuffer lives at MIPS uncached address `0xA8200000`,
uses a 512-pixel stride and is reserved independently from the RPC arena and
payload. The original BSD-licensed PSPSDK 8x8 font is built into the MIPS
compatibility library. Text remains mirrored to the ARM log for headless use.

ARM atomically publishes Vita's real `sceDisplayGetVcount()` and VBlank
timestamp at `0xA8101000`. MIPS VBlank waits observe that counter rather than
approximating a frame with a timer. The active/pending framebuffer model and
NEXTVSYNC activation follow the reversed server-side `kermit_display` state
machine. ARM reads the stable configuration, invalidates its cached view and
either scales PSP 480x272 by 2 or copies an opt-in 960x544 surface 1:1.

This is classified as adapted. HCount and internal buffering are now modeled,
but the Sony event flags, KTLS, interrupt handler and LCDC/DMA/GE operations are
not executed. Callback variants currently behave like their non-callback
counterparts. The reverse evidence and precise remaining gap are in
[`kermit-display.md`](kermit-display.md).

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
