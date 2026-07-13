# VitaMipsSDK

VitaMipsSDK is a bilateral SDK for bare-metal Allegrex applications running
inside the PS Vita compatibility processor. MIPS code uses a small native
runtime and Kermit transport; ARM code owns platform services such as display,
input, audio and files.

Current version: **0.1.0-dev**. This first extraction deliberately keeps the
existing `../VitaMips` launcher and triangle application as the hardware
regression sample while moving reusable code out of its payload.

## Tree

```text
sdk/common/include/vitamips/  shared, versioned wire ABI
sdk/mips/include/vitamips/    Allegrex public API
sdk/mips/src/                 IRQ, cache, MMIO and Kermit transport
sdk/arm/                      provider-side dispatcher state machine
samples/triangle/             extracted MIPS regression application
tests/                        offline ABI/provider-model tests
```

## Build

```sh
make test                 # host tests with ASan/UBSan
make mips                 # libvitamips_mips.a (requires PSPDEV)
make hello-libc           # unmodified PSPSDK-style Hello World
make libc-heap            # malloc/formatting/errno/time conformance
make regression-mips      # build the extracted triangle payload
make                      # both
```

The complete Vita regression build remains `../VitaMips/build.sh`; it builds
and links this SDK before producing the VPK. No PSP kernel libraries are part
of the MIPS runtime.

To package the libc sample in the ARM launcher:

```sh
VITAMIPS_SAMPLE=01-hello-libc ../VitaMips/build.sh
```

`printf`/`puts` reaches ARM through a non-blocking SPSC ring in shared CDRAM.
Overflow is counted instead of stalling Allegrex. The sample link uses Newlib
directly and fails its `check` target if unresolved symbols or PSP import stubs
appear.

The current libc surface and its IRQ restrictions are documented in
[`docs/libc.md`](docs/libc.md).
