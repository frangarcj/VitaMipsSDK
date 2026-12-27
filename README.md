# VitaMipsSDK

VitaMipsSDK is an experimental SDK for running bare-metal MIPS code on the
PS Vita’s Allegrex compatibility processor. Your MIPS program can use familiar
PSPSDK APIs. A companion ARM application handles display, input, audio and
files, and translates supported PSP graphics commands to Vita GXM.

Current version: **0.1.0-dev**. Based on [VitaMips](https://github.com/TheOfficialFloW/VitaMips)
by TheFloW. See [NOTICE.md](NOTICE.md) for credits and licensing.

## Try it

Install PSPDEV and VitaSDK, set `PSPDEV` and `VITASDK` to their installation
directories and add both `bin` directories to your `PATH`.

```sh
VITAMIPS_SAMPLE=01-hello-libc ./build.sh
```

Install the resulting VPK from `dist/` on a homebrew-enabled Vita. For a graphics
experiment, change a colour in a `draw_triangle` call in the [GU sample](samples/15-gu-triangle/main.c)
and build it with `VITAMIPS_SAMPLE=15-gu-triangle ./build.sh`. If something breaks, please
open an issue with the sample name, toolchain versions and steps to reproduce.

Before using the optional network scripts (`deploy.sh`, `capture-frame.sh`
or `tools/pull-shader-cache.sh`), set `VITA_IP` to your console’s IP address
with `export VITA_IP=...`.

## Tree

```text
sdk/common/include/vitamips/  shared, versioned wire ABI
sdk/mips/include/vitamips/    Allegrex public API
sdk/mips/                     CRT, HAL, libc glue and MIPS transport
sdk/arm/                      portable registry, dispatcher and services
sdk/arm/vita/                 SceCompat providers, host library and GXM subsystem
runner/vita/                  reference composition root and packaging
runner/mips/                  sample payload packager
samples/                      MIPS conformance and regression applications
tests/                        offline ABI/provider-model tests
tools/pcbctool/                self-contained PCBC packaging tool
```

## Build

```sh
make test                 # host tests with ASan/UBSan
make mips                 # libvitamips_mips.a (requires PSPDEV)
make hello-libc           # unmodified PSPSDK-style Hello World
make libc-heap            # malloc/formatting/errno/time conformance
make timer-probe          # read-only Allegrex system timer probe
make pspsdk-template      # original PSPSDK ELF template
make controller           # PSPSDK controller snapshot sample
make display-vblank       # visible pspDebugScreen + real VBlank sample
make vita-native-display  # opt-in 960x544 framebuffer sample
make regression-mips      # build the extracted triangle payload
make                      # both
```

Build the default Vita application or select a sample by directory name. Some optional samples require external assets.

```sh
./build.sh
VITAMIPS_SAMPLE=01-hello-libc ./build.sh
VITAMIPS_SAMPLE=02-libc-heap ./build.sh
VITAMIPS_SAMPLE=03-timer-probe ./build.sh
VITAMIPS_SAMPLE=04-pspsdk-template ./build.sh
VITAMIPS_SAMPLE=05-controller ./build.sh
VITAMIPS_SAMPLE=06-display-vblank ./build.sh
VITAMIPS_SAMPLE=07-vita-native-display ./build.sh
VITAMIPS_SAMPLE=08-msfs ./build.sh
VITAMIPS_SAMPLE=09-kermit-basic ./build.sh
VITAMIPS_SAMPLE=10-upstream-interrupt ./build.sh
VITAMIPS_SAMPLE=11-wavegen ./build.sh
VITAMIPS_SAMPLE=12-threadman ./build.sh
VITAMIPS_SAMPLE=13-audiolib ./build.sh
VITAMIPS_SAMPLE=14-audio-audible ./build.sh  # ~4.5 s stereo listening test
VITAMIPS_SAMPLE=22-gu-texture-formats ./build.sh
VITAMIPS_SAMPLE=23-gu-lena ./build.sh         # uses adjacent SuperPSX Lena TIM
VITAMIPS_SAMPLE=24-gu-texture-extended ./build.sh # T16/T32 and DXT1/3/5
VITAMIPS_SAMPLE=29-gu-texture-swizzle ./build.sh  # PSP 16-byte x 8-row tiles
VITAMIPS_SAMPLE=30-gu-texture-mipmap ./build.sh   # two-level automatic LOD
VITAMIPS_SAMPLE=31-gum-texture-3d ./build.sh      # perspective UV + texture matrix
VITAMIPS_SAMPLE=32-gu-alpha-blend ./build.sh      # PSP alpha test + native GXM blend patch
VITAMIPS_SAMPLE=33-gu-alpha-mask ./build.sh       # arbitrary PSP ATEST mask
VITAMIPS_SAMPLE=34-gu-stencil ./build.sh          # PSP stencil compare + ops
VITAMIPS_SAMPLE=42-host-contract ./build.sh       # app-owned ARM main + custom service
```

The ARM side is a host library (`vitamips_host_init/add_service/start/tick/
shutdown`) plus a thin reference runner. Applications register service
bundles through the `VitaMipsServiceOps` contract — including their own
services in the reserved app id range — and may replace the runner with
their own composition root, as `samples/42-host-contract/arm/main.c` does.
See [`docs/host-architecture.md`](docs/host-architecture.md).

MIPS iteration does not need a VPK reinstall. Build and install a
file-loading runner once with `VITAMIPS_PAYLOAD_FROM_FILE=1 ./build.sh`,
then iterate with `PAYLOAD_ONLY=1 ./deploy.sh <sample>`: it rebuilds and
pcbctool-encrypts only the MIPS payload, uploads it to
`ux0:data/VitaMips/payload.bin` and relaunches the title. When that file is
absent the runner uses its embedded payload; a file that is present but
invalid fails start loudly instead of silently running the embedded copy.

Compatible GE textures use shared CDRAM without a per-draw copy by default.
Set `VITAMIPS_GE_ZERO_COPY=0` only to force the staging fallback while
diagnosing texture or cache-coherency problems.

GE application display lists also use a managed KU0/KU1 CDRAM arena without a
per-list copy. A bounded publication fallback remains for libpspgu's internal
K0 initialization list and for lists outside that arena.

T16/T32, DXT and transformed palettes are cached across GE lists. Because real
PSPSDK emits `TFLUSH` from texture setup, reuse requires both an unchanged PSP
descriptor and an unchanged source/CLUT content fingerprint.

MSFS is confined to `ux0:data/VitaMips/ms0` by default. A trusted application
may deliberately expose native Vita paths to MIPS code:

```sh
VITAMIPS_SAMPLE=08-msfs VITAMIPS_MSFS_TRUSTED=1 ./build.sh
VITAMIPS_MSFS_TRUSTED=1 ./deploy.sh 08-msfs
```

This removes the VitaMips root restriction, not Vita kernel permissions. The
runner prints a warning whenever the trusted policy is present.

The mode-3 layer also reproduces lazy `C63`/fini `C6E`, descriptor `_fstat`,
the reversed capacity `devctl`, one allowlisted MSFS `ioctl` and a
callback-free immediate-completion async adaptation. Unknown control commands
remain rejected; background async requires a future MIPS scheduler.

Hardware deployment takes a sample name and enforces a stop/teardown delay:

```sh
./deploy.sh 05-controller
```

`09-kermit-basic` is the transport smoke test. Its build also disassembles the
linked MIPS payload and rejects a regression that removes the Sony-shaped
out-of-line `BC300050` interrupt edge verified on hardware.

No PSP kernel libraries are part of the MIPS runtime. New ARM services are
registered by `(mode, channel, command)` and do not modify the Kermit transport.

To package the libc sample in the Vita runner:

```sh
VITAMIPS_SAMPLE=01-hello-libc ./build.sh
```

`printf`/`puts` reaches ARM through a non-blocking SPSC ring in shared CDRAM.
Overflow is counted instead of stalling Allegrex. The sample link uses Newlib
directly and fails its `check` target if unresolved symbols or PSP import stubs
appear.

The current libc surface and its IRQ restrictions are documented in
[`docs/libc.md`](docs/libc.md).
MIPS services that need PSPSDK-style KU0/KU1 pointers can acquire explicit
CDRAM ranges with `vitamips_cdram_user_region_acquire()` from
`<vitamips/mips/cdram.h>`. Protection is reference counted per 256 KiB block
and restored on last release; cache ownership remains explicit.
The implemented PSPSDK surface and adaptations are listed in
[`docs/pspcompat.md`](docs/pspcompat.md).
Architecture and ownership rules are in
[`docs/architecture.md`](docs/architecture.md). The agreed Newlib boundary and
remaining deferred decisions are recorded in
[`docs/newlib-boundary.md`](docs/newlib-boundary.md).
The cooperative Allegrex scheduler and its deliberate limits are in
[`docs/threadman.md`](docs/threadman.md).
The active task list is maintained in [`docs/roadmap.md`](docs/roadmap.md),
with protocol evidence in
[`docs/kermit-transport.md`](docs/kermit-transport.md).
