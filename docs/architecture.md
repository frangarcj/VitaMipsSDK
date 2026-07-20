# VitaMipsSDK architecture

## Repository boundary

The active product is entirely contained in `VitaMipsSDK`. Its Vita runner,
MIPS payload packager, PCBC tool, SDK libraries, tests and samples are versioned
together. The original separately cloned `VitaMips` repository is historical
PoC material and must not be referenced by build files.

## Dependency direction

```text
runner/vita
  -> sdk/arm/vita platform + transport
  -> sdk/arm/vita shared GXM device/presenter + GE backend
  -> sdk/arm portable runtime + services
  -> sdk/common wire ABI

sample MIPS payload
  -> sdk/mips runtime + HAL + libc glue
  -> sdk/common wire ABI
```

`sdk/common` contains only fixed-width wire data and host-testable helpers. It
must not contain VitaSDK or PSPSDK platform types.

## ARM ownership

- `platform/vita` owns SceCompat lifecycle, CDRAM mapping, payload startup and
  Vita clock acquisition. Specialized Vita adapters are the only other callers
  of dedicated SceCompat contracts such as `sceCompatWriteSharedCtrl`.
- `transport/vita` is the only caller of the Kermit request scanner and return
  APIs. Because Sony's wait blocks per mode, it owns one worker per registered
  `(mode, channel)` route; the single MIPS execution context keeps requests on
  a shared physical response channel serialized.
- The portable service registry maps `(mode, channel, command)` to a handler.
  Duplicate suppression applies only to VitaMips RPCs that explicitly carry a
  sequence; Sony contracts such as MSFS execute every dequeued operation.
- Services validate their own ABI and use injected backends. Display does not
  poll Kermit and Kermit does not call GXM directly.
- `sdk/arm/vita/host.c` is the host library: it owns lifecycle order, the
  transport route table, the control plane and the periodic loop duties
  (clock, input, vblank/blit pacing, log drain), with one ordered teardown
  path shared by shutdown and start failures. Applications and the reference
  runner register `VitaMipsServiceOps` bundles and drive the tick loop; see
  `host-architecture.md`.
- `runner/vita/main.c` is the reference composition root. It only selects
  service bundles and contains no protocol or lifecycle implementation.
  Regression runners register only the routes exercised by the selected
  sample; several commands may share one `(mode, channel)` worker. Bench
  behaviour (run timeout, GE frame capture, evidence dump) lives in the
  separate harness module, which real applications do not link.
- `sdk/arm/vita/src/gxm` owns the single GXM context, memory and shader patcher.
  Its presenter serializes PSP framebuffer blits and GE rendering onto the same
  CDRAM scanout surface. The GE adapter owns address mapping and vertex-format
  dispatch; none of those details belong to the runner.

## MIPS ownership

- `crt` owns entry, sections, stack and transition to `main`.
- `ThreadMan` owns cooperative MIPS contexts, priorities, stacks and blocking
  waits. It saves the Allegrex ABI's callee-saved scalar FPU state; preemption,
  callbacks and the complete VFPU bank remain separate milestones.
- `crt` enables Allegrex CU1/CU2 and initializes FCSR before any module or
  Newlib/libm code. Thread attributes are accepted as PSP metadata, but full
  `THREAD_ATTR_VFPU` isolation is not claimed yet.
- `hal` owns MMIO, IRQ, cache and hardware timers.
- `runtime` owns Kermit client state and shared ABI startup.
- `libc` provides only the syscall boundary required by the selected Newlib.
- Applications and compatibility libraries must not access transport registers.

## Service rule

Before adding input, audio, filesystem or display, audit all related SceCompat
exports and reverse both Sony endpoints. Reuse a suitable Sony contract first.
If none exists, add a service descriptor and handler rather than a command
branch in the Vita transport. Bulk data then uses CDRAM rings or snapshots and
Kermit acts as control/doorbell. See `scecompat-contracts.md`.

The controller is the first application of this rule: ARM publishes the PSP
sample through `sceCompatWriteSharedCtrl`, and MIPS consumes Sony's shared-SRAM
mailbox. It is not routed through the generic service registry.

Display is an explicitly adapted boundary based on the server-side
`kermit_display` state machine. CDRAM offset `0x101000` stores display state and
`0x200000` stores the default 512x272 debug framebuffer; the payload remains at
`0x600000`. ARM owns VBlank publication and presentation, while MIPS owns PSP
API state, pending/active flips and rasterization. `sceDisplay` remains PSP
480x272; an explicit VitaMips extension permits a 960x544 surface without
changing PSPSDK semantics.

Filesystem follows Sony rather than EXTRA: `kermit_msfs` mode 3 carries the
`C5D..C6F` operation family to a Vita I/O worker. VitaMips keeps those command
layouts and confines `ms0:` below an application-owned root. An explicit
ARM-owned trusted policy may expose native Vita device paths to trusted MIPS
applications; it is disabled by default and never changes `ms0:` semantics.
See `kermit-msfs.md`.

Audio output likewise follows Sony: `kermit_audio` produces the final stereo
PCM stream with mode 5, physical channel 1 and command `0x3E4`. Bulk samples
remain in CDRAM and Kermit carries their pointer, frame count, volume and
frequency. Eight PSP channels are coalesced and mixed into logical chunks of
up to 1024 frames on Allegrex; PSPSDK callback workers run on cooperative
ThreadMan. ARM then owns an eight-entry copied queue, resampling and the fixed
44.1-kHz/64-frame Vita BGM port.
Callback scheduling is not part of Kermit or display. See `kermit-audio.md`.

Media Engine uses Sony's mode 6 and physical channel 2, but its outer commands
`0xC5E..0xC60` are only envelopes around a much larger internal operation
dispatcher. VitaMips exposes a typed service boundary for those envelopes and
implements internal operations only after reversing the matching MIPS caller
and ARM receiver. The historical GXM PoC over `0xC60` is transport evidence,
not an ME implementation. See `kermit-me.md`.

Graphics follows the PSP API boundary rather than the historical VitaMips draw
packet. PSPSDK GU/GUM remains MIPS user code and emits ordinary GE command
lists. The MIPS compatibility library owns `sceGe` queue IDs, stalls, waits and
callbacks; a VitaMips doorbell publishes descriptors for CDRAM-resident lists.
The portable ARM GE frontend decodes those commands into a renderer-neutral IR.
The Vita adapter lowers that IR to GXM and generates fixed-function shader
variants as Cg source, compiled at runtime by vitaShaRK/SceShaccCg and cached by
normalized GE state. Kermit never carries copied vertices or textures when the
referenced memory is already visible in CDRAM.

GE state is a persistent device register file owned by the ARM service, not a
fresh collection of defaults per RPC. A new list resets its execution cursor,
fence observations and counters while retaining raster registers changed by
earlier lists, as the PSP device does.

A GE list is also the Vita rendering transaction: begin/end hooks hold the GXM
ownership lock, one scene contains all its clear/draw events, and only list end
presents. Offscreen tests, when needed, must allocate another surface through
the same device; they must not initialize a second standalone GXM runtime.

The bare-metal payload, static data and heap at `0x88600000..0x88800000` are
aliases of the shared CDRAM region at physical `0x08600000..0x08800000`, so ARM
can map their GE lists after normalizing the MIPS address. The first sample
places its list explicitly in a separate CDRAM arena to make ownership
obvious. The GE MIPS module opens that arena as KU0/KU1 for its lifetime, so
PSPSDK's bit-30 alias records through uncached KU1 and the completed
application list reaches ARM without a publication copy. Its internal
`sceGuInit` K0 list retains a bounded K1 fallback. General PSP compatibility
must not extrapolate this result to memory
outside the VitaMips linker range; such pointers require a proven ARM mapping
or bounded staging.

KU0/KU1 visibility is managed independently from allocation. MIPS services
acquire explicit physical CDRAM ranges through the reference-counted region
manager; protection ownership has 256 KiB granularity because that is the
hardware contract. Overlapping services share block references, restore the
inherited nibble on last release and retain an automatic CRT rollback. The
manager does not publish caches: buffer ownership and coherence remain part of
each service protocol.

## Lifecycle order

MIPS bootstrap configures PCBC, completes the special request, then initializes
the shared ABI and Kermit interrupt state. ARM startup is platform,
display/backend, service registration, then transport.
Shutdown requests the transport to stop, stops SceCompat to unblock the scanner,
joins the worker, destroys service backends and finally uninitializes SceCompat.
