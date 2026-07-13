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
  APIs. It serializes all registered `(mode, channel)` routes in one thread.
- The portable service registry maps `(mode, channel, command)` to a handler.
  Duplicate suppression is maintained independently for every route.
- Services validate their own ABI and use injected backends. Display does not
  poll Kermit and Kermit does not call GXM directly.
- `runner/vita/main.c` is the composition root. It selects services and owns the
  application loop, but contains no protocol implementation.

## MIPS ownership

- `crt` owns entry, sections, stack and transition to `main`.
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

## Lifecycle order

Startup is platform, display/backend, service registration, then transport.
Shutdown requests the transport to stop, stops SceCompat to unblock the scanner,
joins the worker, destroys service backends and finally uninitializes SceCompat.
