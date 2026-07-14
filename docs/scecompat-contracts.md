# SceCompat contract policy

SceCompat is not only the Kermit request scanner. It also exposes dedicated
contracts for controller publication, shared SRAM, display synchronization,
interrupts, peripheral state and lifecycle. VitaMipsSDK must inventory those
contracts before defining a replacement ABI.

Standalone ownership of the Allegrex and the 16 Kermit mode queues lets
VitaMips choose its routing policy. It does not make Sony's specialized shared
state protocols irrelevant. Reusing a known Sony contract gives us tested
coherency and PSPEmu-compatible semantics; a VitaMips contract is appropriate
only when no suitable contract exists or when a deliberately different native
fast path is justified.

## Selection order

For every new subsystem:

1. locate every related userland and kernel SceCompat export;
2. reverse both the ARM producer/consumer and the MIPS counterpart;
3. record layout, ownership, synchronization and lifecycle;
4. reproduce it in an offline model and ABI tests;
5. validate the smallest safe operation on hardware;
6. reuse the Sony contract when it fits;
7. otherwise define a versioned VitaMips service and explain the divergence.

Kermit `WaitAndGetRequest`/`ReturnValueEx` remains the extensible RPC mechanism.
CDRAM rings remain suitable for bulk data when Sony provides no reusable path.

## Export inventory and disposition

| Area | SceCompat exports | VitaMipsSDK disposition |
|---|---|---|
| Lifecycle | `InitEx`, `Start`, `WaitSpecialRequest`, `Stop`, `Uninit` | Used by the platform backend |
| CDRAM/cache | `AllocCdramWithHole`, `Cache` | Used; keep ownership in the Vita platform layer |
| Kermit transport | `WaitAndGetRequest`, `ReturnValueEx` | Used for registered custom services |
| Controller | `WriteSharedCtrl` | Use the Sony mailbox contract |
| Shared SRAM | `ReadShared32`, `WriteShared32` | Use only after assigning known locations and side effects |
| Interrupts | `Interrupt`, `WaitIntr` | Reverse interrupt codes and ownership before use |
| Display | `FrameBufferInit`, `LCDCSync`, `SetDisplayConfig`, `GetPrimaryHead` | PSP API subset adapted; native Sony path still under audit |
| Power/peripherals | `GetPeripheralState`, `GetStatus`, `GetUpdateState`, `SetUpdateState` | Candidate platform services; reverse semantics first |
| Suspend | `SuspendResume`, `SetSuspendSema` | Candidate lifecycle integration |
| Licensing | `SetRif` | Used during platform startup |
| Sony policy/data | IdStorage, DAT, DevInf, title-list, secure-tick and PocketStation helpers | Do not expose as general SDK primitives without a concrete need |

The authoritative local declarations are VitaSDK's `psp2/compat.h` and
`SceCompat.yml`. Names alone are not a complete contract: unknown arguments,
locations and interrupt codes remain unknown until both sides are traced.

## Bootstrap ordering: confirmed

The ARM client follows `sceCompatInitEx(1)`, license selection,
`sceCompatStart()` and `sceCompatWaitSpecialRequest(1)`. On MIPS, both the
original VitaMips payload and its Sony-derived bootstrap configure the PCBC
registers and complete the `0xBFC00FC0` special-request exchange before
initializing application-owned CDRAM or the Kermit interrupt state.

This order is part of the platform contract, not a libc concern. The SDK
temporarily moved shared-ABI, log and clock initialization before the special
request during the Newlib extraction. It now preserves the observed bootstrap
order and initializes those facilities only after the handshake. Hardware
validation must treat a `sceCompatWaitSpecialRequest` error separately from a
Kermit route failure because the request scanner has not started at that point.

## Controller contract: confirmed

`ScePspemu` reads a Vita `SceCtrlData`, converts it to the PSP 16-byte layout
and calls `sceCompatWriteSharedCtrl`. No Kermit mode request is sent per sample.

The shared SRAM protocol consumed by `kermit_ctrl.prx` is:

| Address | Meaning |
|---|---|
| `0xBFC00120` | 16-byte PSP controller sample |
| `0xBFC00140` | commit word mirroring the sample timestamp |

The MIPS reader snapshots the commit word, copies the mailbox and retries when
the copied timestamp differs. VitaMips reproduces that ordering. The ARM runner
publishes with `sceCompatWriteSharedCtrl`; the compatibility library no longer
uses a private CDRAM seqlock or a Kermit request for each frame.

The current milestone intentionally exposes only the latest stable sample.
Sony's `kermit_ctrl.prx` additionally maintains a 64-entry MIPS-side history,
sampling policy and event-flag wakeups. Reproducing that behavior is required
before claiming full PSP controller compatibility, but is not required by the
callback-free `05-controller` bring-up sample.

The peripheral call with NID `0x9EF7501D` and the word at `0xBFC00188` remain
unresolved. They must not be guessed into the implementation.

## Display contract: partial

Sony initializes compat display resources with `sceCompatFrameBufferInit` and
uses `sceCompatLCDCSync`, while `kermit_display.prx` supplies the PSP-side
Display API, buffering and event behavior. The exact argument contract and all
shared state are not yet sufficiently understood to reuse that path safely.

For bring-up, VitaMips labels its display implementation as adapted: MIPS
publishes a stable framebuffer configuration in CDRAM, ARM publishes the real
Vita VBlank count, and the runner scales the PSP surface for presentation.
This is sufficient for `pspDebugScreen` and measurable VBlank waits, but it is
not evidence that the complete Sony display contract has been implemented.
