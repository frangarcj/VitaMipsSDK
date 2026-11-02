# Host architecture plan

Status: approved direction, in progress. This document records the agreed
runner redesign and the migration order. Each step leaves the tree green
(`make test` plus representative sample builds) and does not change the wire
ABI or the MIPS side until explicitly stated.

## Motivation

The original `runner/vita/main.c` mixed four concerns in one translation
unit: manual field-by-field service wiring, per-sample configuration through
compile-time service-selection defines (removed in step 5), the
application loop (clock, input, vblank,
blit pacing, log drain, GE capture) and teardown, with the error-path cleanup
cascade duplicated by hand. A large application — the canonical target is a
PSX arcade emulator with custom services — needs every service at once, its
own ARM code, and cannot live on per-sample `#ifdef`s.

The layer below the runner (`sdk/arm`) is already well factored: platform,
transport, portable service registry with descriptors and control-plane
negotiation. The redesign makes that layer the official product surface.

## Target shape

Two levels, both supported:

1. `libvitamips_host` — the runner as a library. Owns lifecycle, the service
   registry and the tick scheduler. Applications that want their own ARM
   `main()` link this and compose what they need.
2. A thin reference runner built on top of the host library. Samples and
   simple "pure MIPS" applications use it unchanged.

### Host lifecycle object

```c
VitaMipsHost host;
vitamips_host_init(&host, &config);          /* payload, license, policies */
vitamips_host_add_service(&host, &psx_gpu);  /* app-defined services */
vitamips_host_start(&host);                  /* platform -> gxm -> services
                                                -> transport -> arm_ready */
while (vitamips_host_tick(&host)) {
    /* optional app ARM work */
}
vitamips_host_shutdown(&host);               /* ends the process; does not return */
```

Internally an init stack (LIFO of teardown callbacks) replaces the duplicated
cleanup cascades: every started subsystem pushes its teardown, and both the
error path and the normal exit unwind the same stack. The hardware-derived
ordering invariant (join every Compat producer before `sceCompatStop`) is
encoded once, in the stack order.

### Service contract v1

A service is one registered bundle with lifecycle, not N manual
`(mode, channel, command)` entries:

```c
typedef struct VitaMipsServiceOps {
    const VitaMipsServiceDescriptor *descriptor; /* id, ABI, caps, commands */
    int  (*start)(void *ctx, struct VitaMipsHost *host);
    int  (*handle)(void *ctx, const VitaMipsKermitRequest *req,
                   uint64_t *response);
    void (*tick)(void *ctx, uint64_t now_us);    /* optional periodic work */
    void (*suspend)(void *ctx);                  /* optional */
    void (*resume)(void *ctx);                   /* optional */
    void (*stop)(void *ctx);
} VitaMipsServiceOps;
```

The host expands the descriptor's command range into Kermit routes. Custom
application services use the same struct plus the dynamic descriptor
negotiation the control plane already implements; the contract is the
official door, not a runner-internal detail. Descriptors carry ABI version
and capabilities so MIPS code discovers availability at runtime.

### Loop policy moves into services

Periodic duties leave `main()` and become each owner's `tick()` with its own
cadence: clock publish (platform), pad polling (input), vblank publish and
blit pacing (display), log drain (log). `vitamips_host_tick()` runs due
tickers and returns 0 on exit request or MIPS exception. The blit pacing
heuristic lives with the display code it belongs to.

### Harness split

Test-bench behaviour becomes a separate `harness` module registered on top of
the host like any other client: run timeouts (9 s / 120 s), PPM frame capture,
Kermit metrics/trace dump at exit, ARM counter reset. Samples link
`reference runner + harness`; real applications link only the host.

### Runtime service activation (steps 5+)

All standard services compile always; the payload negotiates which it uses
through the control plane. Binary size is irrelevant next to the GXM/GE
backend; the `#ifdef` matrix dies; one runner VPK can run any payload; and
what tests compile is what every build runs. Only two knobs remain
configuration rather than `#ifdef`: the MSFS trusted policy (runtime host
config, security decision owned by the app) and `VITAMIPS_GE_ZERO_COPY`
(diagnostic flag). Sony-contract routes (MSFS mode 3, audio mode 5) register
always; handlers reject cleanly when the service was not activated.

### Consequences (steps 6-7)

- Sample = a folder plus a small manifest (name, extra checks). `build.sh`
  enumerates folders; the twin `case` lists die.
- Payload loading from `ux0:data/VitaMips/` instead of an embedded resource
  turns MIPS iteration into copying one file. Requires verifying `pcbctool
  -e` can be applied to the deployed file (nothing in the build ties it to
  VPK packaging).

## Migration order

1. [x] Single teardown path (`host_unwind`), shared by shutdown and every
   start failure, with the hardware-derived join-before-Stop ordering
   encoded once.
2. [x] `VitaMipsServiceOps` contract in `sdk/arm/include/vitamips/arm/
   service_ops.h`; every runner service converted to a bundle (MSFS's 19
   entries and audio's 6 collapse to one registration each). App id range
   `0x1000..0x10ff` added to the wire ABI. Offline coverage in
   `tests/test_service_ops.c`.
3. [x] Loop policy owned by the host (`sdk/arm/vita/src/host.c`): clock,
   input + SELECT+START, vblank/blit pacing, log drain; bundles get
   `tick()`/`resume()` hooks on the same loop.
4. [x] Harness split into `sdk/arm/vita/src/harness.c` (timeout, START
   debug exit, GE capture, evidence dump); `runner/vita/main.c` is bundle
   selection plus the loop. Steps 1-4 landed 2026-07-20; hardware
   revalidation pending.
5. [x] Runtime activation; sample `#ifdef`s die; single runner binary. All
   standard services now compile and register in every build and the payload
   activates what it uses through control-plane negotiation; only the MSFS
   trusted policy and the GE zero-copy/format-probe diagnostics remain as
   service knobs (plus the suspend-timeout and upstream-interrupt bench
   defines). Hardware revalidation pending.
6. [x] Sample manifests; data-driven `build.sh`. Each sample declares its
   dist name, source, libraries, features, extra codegen checks and hardware
   assertion in `samples/<sample>/sample.mk`, and `build.sh`, `deploy.sh`,
   `runner/mips/Makefile` and the runner CMake consume that manifest instead
   of duplicated per-sample lists — adding a sample is one folder.
7. [x] Payload from file (emulator/loader flow enabler). A runner built with
   the opt-in `VITAMIPS_PAYLOAD_FROM_FILE=1` knob sources the MIPS payload
   from `ux0:data/VitaMips/payload.bin` when it exists, and a file that is
   present but invalid (empty, over the 1 MiB limit, or unreadable) fails
   start loudly instead of falling back to the stale embedded copy.
   `VITAMIPS_PAYLOAD_ONLY=1 ./build.sh` stops after pcbctool encryption and
   `PAYLOAD_ONLY=1 ./deploy.sh <sample>` uploads only that file and
   relaunches, so MIPS iteration is one file copy instead of a VPK
   rebuild+reinstall.

Steps 1-4 fix the architecture; 5-7 turn the tree into the importable SDK.

## Reference sample

`samples/42-host-contract` (hardware-validated 2026-07: `adds=8/8 stat=1
echo=1 reject=1` PASS on Vita) demonstrates
the new architecture end to end:

- Its own ARM composition root (`arm/main.c`) linking `libvitamips_host`,
  proving the "app owns main()" level.
- A custom ARM service (`sample.counter`) defined entirely inside the sample
  with `VitaMipsServiceOps` and a dynamic descriptor — the pattern a PSX
  emulator would use for `psx.gpu` / `psx.spu` / `psx.cdrom`.
- A MIPS payload that discovers the service through control-plane
  negotiation, exercises its commands and reports through the log ring.
