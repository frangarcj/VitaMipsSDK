# VitaMipsSDK architecture and performance review

Date: 2026-07-25

Status: review only; no fixes from this document have been applied.

## Purpose

This document records a code review of VitaMipsSDK for another engineer or AI
to validate and implement. The overall architecture is sound for a reverse
engineering project, but the current tree still has two release-blocking
ownership races and several lifecycle, scalability and performance issues.

Do not overwrite unrelated user changes. The worktree changed concurrently
while this review was being written. At final handoff `git status --short`
showed in-progress changes in `runner/vita/CMakeLists.txt`, `runner/vita/main.c`,
`sdk/arm/src/services/input.c`, `sdk/common/include/vitamips/rpc.h` and
`sdk/mips/src/runtime.c`, plus new BSOD/debug-font files. These changes were not
made or reviewed here. Re-run `git status` before implementation, preserve all
concurrent work and revalidate any finding that overlaps those files.

## Validation baseline

The following completed successfully on the reviewed tree:

```sh
make test
make mips
cmake --build build/vita --clean-first --parallel 4
git diff --check
```

All portable tests passed under ASan/UBSan and the ARM Vita VPK built cleanly.
These checks do not simulate real SceCompat request concurrency, GPU resource
lifetime or suspend/shutdown behavior, so they do not disprove the findings
below.

## Architectural strengths to preserve

- GU/GUM runs on Allegrex and emits ordinary PSP GE command lists.
- Kermit is used as control/doorbell transport; bulk vertices and textures stay
  in shared memory.
- The portable GE decoder is separated from the Vita/GXM lowering backend.
- CDRAM framebuffer memory is the source of truth and scanout is centralized.
- One GXM context and one presentation owner serialize native rendering.
- State/range/overflow validation in the portable components is generally
  careful.
- Rejected GE lists are consumed so that one unsupported list does not wedge
  the entire queue.
- Host, platform, services and harness have clear conceptual boundaries.

## Findings

### P0: Kermit request storage is reused while requests are in flight

Evidence:

- `sdk/common/include/vitamips/rpc.h:30-32` defines a request base and a
  0x100-byte stride.
- `sdk/mips/src/pspcompat_ge.c:61-62`, `sdk/mips/src/audio.c:11-12`,
  `sdk/mips/src/msfs.c:10-11` and `sdk/mips/src/service.c:9-10` all point to the
  same `VITAMIPS_REQUEST_BASE` instead of owning stable request storage.
- `sdk/mips/src/pspcompat_ge.c:422-436` starts an asynchronous request and
  returns while the ARM side may still be reading it.
- `sdk/mips/include/vitamips/mips/runtime.h:44-47` explicitly requires the
  request and response to remain untouched until `finish`.
- `sdk/mips/src/runtime.c:431-435` invokes the GE drain hook only after a
  synchronous caller has already populated/overwritten the shared request.

Impact:

- Audio on channel 1 can overwrite a GE request still in flight on channel 0.
- MSFS or another channel-0 service can overwrite the GE request before the
  busy-channel drain occurs.
- ARM can observe a mismatched command, partially replaced arguments or a
  request routed to the wrong handler.
- Expected symptoms are intermittent `wk_bad`, timeouts, rejected GE lists or
  failures whose timing changes when logging is enabled.

Required direction:

1. Callers build requests in private/local storage, not in the active hardware
   slot.
2. The runtime acquires or drains the target physical channel before publishing
   any new request bytes.
3. The runtime copies a complete snapshot to stable storage such as
   `VITAMIPS_REQUEST_BASE + channel * VITAMIPS_REQUEST_STRIDE` and points the
   command slot at that snapshot.
4. Published storage remains immutable until the matching response is finished.
5. Same-channel requests must not touch the slot before the asynchronous owner
   is drained. Per-channel addressing alone does not solve GE versus MSFS on
   channel 0.

Acceptance criteria:

- Add a host-testable model that starts async GE, attempts audio concurrently,
  then attempts a same-channel MSFS/control request.
- Verify the original GE snapshot remains byte-identical until its completion.
- Verify every request receives the response associated with its own command.
- Re-run the real gpSP workload with GE, audio and MSFS active and require zero
  Kermit timeouts/`wk_bad` responses.

### P0: GPU reads can outlive the vertex and texture staging allocations

Evidence:

- `sdk/arm/vita/src/gxm/ge.c:514-527` resets `ge_vertex_cursor` to zero at the
  beginning of every new list.
- `sdk/arm/vita/src/gxm/ge.c:633-647` only calls `sceGxmEndScene()` at list end;
  it does not wait for GPU completion.
- `sdk/arm/vita/src/gxm/ge_texture.c:403-410` says a completed list is safe for
  eviction because presentation calls `sceGxmFinish()`.
- That premise is stale: the current GE list-end path does not present or call
  `sceGxmFinish()`. Normal presentation is a later scanout scene.
- The only normal `sceGxmFinish()` calls are destruction and explicit frame
  capture, not each GE frame.

Impact:

The CPU can overwrite normalized vertices, converted texture pixels or palette
data while an earlier GXM scene is still consuming those addresses. Depending
on GPU timing this can produce corrupt geometry, texture flicker or rare GPU
faults.

Required direction:

- Introduce per-scene/per-frame resource arenas with explicit GPU ownership.
- A minimum design is three rotating vertex/texture arenas plus one
  `SceGxmNotification` or equivalent completion fence per arena.
- An arena cannot be reset or evicted until its completion notification has
  been observed.
- Preserve the rule across target switches and incremental GE stalls, not only
  across complete lists.
- `sceGxmFinish()` may be used temporarily to prove the diagnosis, but must not
  be the production solution because it serializes CPU and GPU.

Acceptance criteria:

- Stress with several lists per vblank that write distinguishable vertex and
  texture patterns.
- Artificially delay GPU completion and verify later lists cannot overwrite an
  arena still in flight.
- Run frame captures repeatedly and require stable hashes without inserting a
  global `sceGxmFinish()` per list.

### P1: The suspend acknowledgement thread has no lifecycle owner

Evidence:

- `sdk/arm/vita/src/platform.c:156-160` stores callbacks in a global singleton.
- `sdk/arm/vita/src/platform.c:181-220` creates two semaphores inside an
  infinite worker and never destroys them.
- The return value of `sceCompatSetSuspendSema()` is ignored.
- `sdk/arm/vita/src/platform.c:348-367` discards the thread UID after starting
  it.
- There is no matching stop, join, unregister or delete operation.

Impact:

After host shutdown the worker may remain blocked with pointers to a destroyed
host/GXM object. Recreating the host in one process is unsafe, resources leak,
and a late power event can dereference stale state.

Required direction:

- Move the worker UID, semaphore UIDs, stop state and callbacks into
  `VitaMipsVitaPlatform`.
- Check every create/register/start result and roll back in reverse order.
- Add an explicit stop operation that unregisters or neutralizes Compat suspend
  semaphores, wakes the worker, joins it and deletes all kernel objects.
- Decide whether failure to install suspend handling is fatal. Silently
  continuing currently advertises a host that cannot safely suspend.

Acceptance criteria:

- Start and stop the host repeatedly in one process without leaked kernel
  objects or stale callbacks.
- Exercise two suspend/resume cycles, then orderly shutdown.
- Inject failure at each thread/semaphore/register stage and verify rollback.

### P1: Transport teardown can discard handles to live workers

Evidence:

- `sdk/arm/vita/src/host.c:149-167` requests worker stop and tries to join before
  `sceCompatStop()` after a successful start.
- Workers can remain blocked in `sceCompatWaitAndGetRequest()` and cannot
  observe `transport->running == 0`.
- `sdk/arm/vita/src/transport.c:171-184` waits only 500 ms, ignores timeout,
  clears the stored UID anyway and does not delete or terminate the worker.
- Service and GXM teardown then proceeds immediately.

Impact:

A worker may wake after the service registry, backend or platform it references
has been destroyed. Startup error paths also leak created-but-never-started
threads, and the readiness loop at `transport.c:159-161` is unbounded.

Required direction:

- Prefer an explicit poison/shutdown request that wakes each scanner without
  changing Compat state, followed by a real join.
- If the hardware contract requires `sceCompatStop()` to unblock the scanner,
  use Stop then join and validate that ordering on hardware.
- `vitamips_vita_transport_join()` should return status and must retain the UID
  on timeout so the caller can retry cleanup.
- Track created and started states independently and delete dormant threads.
- Bound the route-ready wait and roll back all previously created routes.

Acceptance criteria:

- Shutdown with all routes idle and blocked in the scanner.
- Shutdown while one handler is active.
- Inject failure while starting each route.
- No worker may run after service stop or platform finish.

### P1: Partial GXM initialization leaks global and mapped resources

Evidence:

- `sdk/arm/vita/src/gxm/device.c:127-344` contains many direct error returns
  after creating the mutex, initializing GXM, mapping memory or creating
  context/targets/programs.
- `*out` is assigned only after complete success at `device.c:341-343`.
- `vitamips_vita_gxm_destroy()` returns immediately unless
  `gxm->initialized` is set at `device.c:347-351`.
- Consequently the host cannot clean a partially initialized object.

Impact:

A single initialization failure can leave GXM globally initialized, retain
memblocks/maps/context objects and make a retry fail until process exit.

Required direction:

- Give `vitamips_vita_gxm_create()` one `fail:` path.
- Track each initialized resource independently, or make destruction safe for
  every partial state.
- Do not use one final `initialized` bit as the prerequisite for all cleanup.
- Apply the same staged rollback to GE shader initialization and lazy scanout
  shader initialization.

Acceptance criteria:

- Fault-inject every allocation and GXM call.
- After each injected failure, a second complete create/destroy cycle succeeds.
- No memblock, mapping, shader-patcher object or GXM global state remains live.

### P1: A failed display queue submission can permanently stop scanout

Evidence:

- `sdk/arm/vita/src/gxm/presenter.c:11-25` increments
  `vitamips_gxm_pending_flips`, calls `sceGxmDisplayQueueAddEntry()`, and rotates
  front/back indices regardless of the result.
- On failure no callback runs to decrement the counter.
- `sdk/arm/vita/src/gxm/scanout.c:169-173` skips scanout whenever the pending
  counter reaches the configured maximum.

Impact:

One AddEntry failure can leave the pending count permanently elevated and make
all later scanout attempts skip. The front/back state may also claim that an
unqueued buffer was presented.

Required direction:

- Increment before AddEntry to remain safe against an early callback, but
  atomically decrement again if AddEntry fails.
- Rotate `front`/`back`, clear dirty state and update present metrics only after
  success.
- Record a failure counter for hardware diagnosis.

Acceptance criteria:

- Mock one AddEntry failure and verify the next scanout succeeds.
- Verify pending flips returns to its prior value and front/back do not change
  on failure.

### P2: The GXM mutex covers CPU-heavy decoding and can block the host loop

Evidence:

- `sdk/arm/vita/src/gxm/ge.c:514-527` acquires the global GXM mutex at GE list
  begin.
- `sdk/arm/src/services/ge.c:130-167` holds that ownership while the complete
  list is decoded and all draw callbacks execute.
- This includes CDRAM cache maintenance, vertex conversion, texture hashing,
  texture transformation and GXM emission.
- `sdk/arm/vita/src/gxm/scanout.c:230-241` uses a blocking lock even though the
  scanout comments promise not to block the host loop.

Impact:

A long list or large staged texture can block the 60 Hz scanout and delay the
host's clock publication, input, logging and power-event polling.

Required direction:

- Immediate low-risk fix: use `sceKernelTryLockMutex()` for periodic scanout and
  skip the current vblank when GE owns GXM.
- Medium-term: decode and validate into bounded IR outside the GXM lock, then
  lock only while emitting the prepared work to the immediate context.
- Keep memory lifetime/fence rules explicit if preparation is moved outside the
  lock.

Acceptance criteria:

- A deliberately expensive GE list must not stall host clock/input publication
  for the full decode duration.
- Scanout must report skips rather than block.
- Suspend quiesce still obtains exclusive ownership and drains safely.

### P2: Texture cache hits still scan and invalidate complete textures

Evidence:

- `sdk/arm/vita/src/gxm/ge_backend.c:263-268` invalidates every referenced
  texture range before the backend knows whether CPU staging is necessary.
- `sdk/arm/vita/src/gxm/ge_texture.c:381-395` hashes every source byte before a
  cache lookup.
- `sdk/common/src/ge_texture_codec.c:22-37` deliberately removes
  `flush_sequence` from descriptor comparison even though the decoder tracks
  `TFLUSH` at `sdk/common/src/ge.c:530-532`.

Impact:

A 512x512 RGBA texture requires a 1 MiB invalidate/read/hash per draw. Reusing
it ten times traverses roughly 10 MiB just to establish cache hits. FNV's
byte-at-a-time 64-bit multiply is particularly expensive on a 32-bit ARM CPU.

Required direction:

- Treat PSP `TFLUSH` as the texture-cache generation and use
  address+descriptor+generation for O(1) lookup.
- Stage a transformed texture at most once per generation.
- Do not perform ARM CPU cache maintenance for direct GPU-only CDRAM paths.
- Move invalidation into the paths where the ARM CPU actually reads/hash/copies
  the source.
- Keep content hashing only as an optional diagnostic to detect clients that
  violate PSP cache-flush semantics.

Acceptance criteria:

- Multiple draws of one texture after one `TFLUSH` perform one stage operation
  and O(1) later lookups.
- A later `TFLUSH` causes exactly one restage.
- Direct compatible textures cause no full-source ARM read/hash.
- Compare CPU time and frame rate using gpSP's texture-heavy scenes.

### P2: GE batching limits are too small for general PSP workloads

Evidence:

- `sdk/common/include/vitamips/ge_primitive.h:8-10` caps one PSP primitive at
  96 input vertices and 576 lowered vertices.
- `sdk/arm/vita/src/gxm/ge_backend.c:139-142` rejects larger draw calls.
- `sdk/arm/vita/src/gxm/gxm_internal.h:26` provides only 4096 normalized
  vertices for the whole list.
- `sdk/arm/vita/src/gxm/ge.c:548-556` fails when the monotonic per-list arena is
  exhausted.

Impact:

Large `sceGuDrawArray()` calls and lists containing many sprites/draws fail even
when GXM could render them. This is enough for current samples and gpSP but is a
hard compatibility ceiling.

Required direction:

- Decode large PSP primitives in bounded chunks while preserving strip/fan and
  indexed-primitive continuity.
- Replace the fixed per-list arena with the fenced rotating/ring allocator from
  the P0 GPU-lifetime fix.
- Expose telemetry for high-water mark, chunk count and allocation stalls.

Acceptance criteria:

- Test draws above 96 input vertices.
- Test a list exceeding 4096 normalized vertices.
- Verify triangle strip/fan seams and indexed continuity across chunks.

### P2: Depth-buffer addressing is absent from the renderer state

Evidence:

- `VitaMipsGeRasterState` in `sdk/common/include/vitamips/ge.h:169-226` stores
  only color framebuffer address/stride/format.
- The command model does not retain the PSP depth-buffer pointer/width pair.
- `sdk/arm/vita/src/gxm/ge.c:476-507` allocates one private PSP depth/stencil
  surface and reuses it for all PSP render targets.

Impact:

The current architecture cannot faithfully preserve depth memory, switch depth
targets, support offscreen depth passes or expose depth results through PSP
memory. PSP stencil semantics also interact with framebuffer alpha, while the
current GXM stencil storage is private.

Required direction:

- Decode and retain ZBP/ZBW address and stride in the GE raster state.
- Decide which PSP depth formats can map directly to GXM and which require a
  mirror/conversion strategy.
- Associate depth/stencil ownership with the selected PSP render target rather
  than with one global private surface.
- Document and test framebuffer-alpha/stencil behavior explicitly.

Acceptance criteria:

- Switch between two color/depth target pairs and recover the previous depth
  contents.
- Run an offscreen depth pass followed by reuse.
- Validate stencil and framebuffer alpha observations from PSP-visible memory.

### P3: Fixed shaders are compiled at runtime on every start

Evidence:

- `sdk/arm/vita/src/gxm/ge.c:116-200` compiles eight fixed Cg strings during GE
  startup.
- `sdk/arm/vita/src/gxm/scanout.c:33-89` lazily compiles two more fixed shaders.
- Host startup fails if vitaShaRK/SceShaccCg is unavailable, even though these
  programs are not generated from runtime state.

Impact:

Startup is slower and production unnecessarily depends on the runtime compiler.

Required direction:

- Ship precompiled GXP for fixed GE and scanout shaders.
- Retain vitaShaRK only for shader variants that genuinely require runtime
  generation.
- If dynamic compilation remains, persist a versioned disk cache keyed by
  source and compiler/ABI version.

## Recommended implementation order

1. Fix Kermit request snapshot/ownership and add overlap tests.
2. Add fenced rotating GPU arenas for vertices, textures and palettes.
3. Make suspend and transport workers fully owned and joinable.
4. Implement staged GXM rollback and safe presenter error handling.
5. Make periodic scanout nonblocking on the GXM mutex.
6. Replace per-draw texture hashing with `TFLUSH` generations.
7. Lift primitive/arena limits using chunking and the fenced allocator.
8. Model ZBP/ZBW and target-specific depth/stencil memory.
9. Precompile fixed shaders and reserve runtime compilation for real variants.

The first two items should be treated as correctness blockers. Avoid combining
them with broad feature work: each changes ownership semantics and needs focused
hardware evidence.

## Final validation matrix

After implementation, run at least:

```sh
make test
make mips
cmake --build build/vita --clean-first --parallel 4
git diff --check
```

Hardware validation should additionally cover:

- gpSP with simultaneous GE, audio and MSFS traffic;
- repeated texture-heavy frames with stable captures;
- several GE lists per vblank;
- display queue failure/recovery instrumentation;
- idle and active shutdown;
- two suspend/resume cycles followed by shutdown;
- host start/stop/start in one process if that is an intended public contract;
- zero Kermit timeouts and zero unexpected `wk_bad` responses.

Record frame hashes, Kermit counters, texture cache metrics, vertex-arena high
water marks and shutdown thread results. Passing compilation and portable tests
alone is insufficient for these ownership changes.

## Validation addendum (2026-07-26)

Every finding was re-verified against HEAD `2f6d01f` before implementation.
All ten findings are confirmed in substance. Corrections and additions:

- The concurrent-changes caveat in the header is now moot: those edits landed
  as `da61eb3`, `cb65c20` and `2f6d01f`. `da61eb3` only removes redundant CPU
  cache maintenance on GPU-only framebuffer paths and does not overlap any
  finding.
- P0 Kermit: the conclusion is right but the cited mechanism is off.
  `runtime.c:431-435` is stale (the drain-hook site is now ~490-493), and the
  real defect is that callers write payload bytes into the shared slot before
  the runtime's per-channel busy gate ever runs. The review missed that a
  per-channel busy flag already serializes the commit step, that
  `samples/triangle` already demonstrates the correct per-channel-slot idiom,
  and that ARM locates requests through per-request tokens
  (`vitamips_request_token_offset`), so the snapshot fix needs no ARM protocol
  change. The drain hook is a single global pointer and must become
  channel-scoped.
- P0 GPU lifetime: confirmed and slightly understated. GE scenes are created
  with NULL vertex/fragment sync objects, so no existing mechanism orders CPU
  arena reuse against the GPU; the safety comment at `ge_texture.c:403-405` is
  false at HEAD.
- P2 texture cache: the cost analysis is correct, but the review presents the
  `flush_sequence` exclusion as an oversight. It is a deliberate, tested
  decision (`tests/test_ge_texture_codec.c:123-137`). Adopting TFLUSH
  generations is a semantic change that must update that test intentionally
  and accept one restage per conservative TFLUSH.
- P2 scanout: the acceptance criterion "suspend quiesce still obtains
  exclusive ownership" is not true even today — `host_suspend_quiesce` →
  `vitamips_vita_gxm_drain_presents` never takes the GXM mutex. Closing that
  gap is additional, unlisted work.
- P2 depth: understated — ZBP/ZBW are absent from the command enum entirely;
  the decoder silently ignores those opcodes.
- P3 shaders: easier than implied. The build already embeds precompiled GXP
  (`runner/vita/shaders/clear_{v,f}.gxp` via `add_resources`), so the
  precedent exists; but the repo contains no offline Cg compiler step, so new
  GXP generation needs external tooling. A versioned disk cache is the
  implementable in-repo fallback.
- Testing reality: nothing under `sdk/arm/vita` builds on host and there is no
  `sce*` mock seam, so most acceptance criteria are hardware-only as written.
  Host-side TDD is possible only by extracting pure logic (channel-slot state
  machine, arena accounting, cache keying, primitive chunking) into portable
  units; the implementation follows that approach.
