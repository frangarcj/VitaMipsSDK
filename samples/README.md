# Samples

`triangle/mips/main.c` is the MIPS half of the hardware regression. It is
packaged by the self-contained runner in `../runner`.

The first source-conformance target will be `01-hello-libc`, based on PSPSDK's
`libcglue/light_elf` sample. It compiles from the PSPSDK-style source with our
CRT and Newlib glue, and its ARM log has been verified on real Vita hardware.

`02-libc-heap` is a purpose-built conformance sample because PSPSDK has no small
standalone allocator sample. It reports individual results for malloc/calloc/
realloc/free, formatting, parsing, errno, monotonic time and Vita RTC time.

`03-timer-probe` reads two snapshots from all four Allegrex system timers. It
does not write control, prescaler or compare registers; hardware results decide
whether a timer can later be reserved by the runtime.

`25-mmu-probe` is intentionally separate from normal bootstrap. It confirms
that Allegrex reports `Config.M=0` and therefore has no Config1/TLB, then reads
the coarse memory-protection and size-control registers used by Sony. The build
rejects any `tlbr`, `tlbwi` or `tlbwr`; the sample never writes memory-control
state.

`26-ku1-fault-probe` performs the single read that previously caused an
exception storm. The fatal dispatcher now snapshots Cause/EPC/BadVAddr and
halts MIPS, while ARM observes the commit word and tears SceCompat down early.
The expected result is one DBE (`ExcCode=7`, Cause `0x1c`) whose EPC is the
load from `0x48040000`, not a successful read. Allegrex does not update
BadVAddr for DBE; no protection register or CDRAM byte is written.

`27-memory-alias-probe` reproduces Sony's `C -> F` transition for one 256 KiB
CDRAM block, reads a seeded word through KU0 and KU1, then restores the word
and the complete protection register. A one-load assembly guard gives the
exception handler an explicit recovery EPC; even an unexpected DBE executes
the same rollback before returning a failed probe instead of halting MIPS.

`28-cdram-region-lifecycle` validates the production ownership layer rather
than another raw register probe. Two handles overlap on one protection block;
releasing the outer region restores its private block while retaining `F` for
the shared block, and the last release restores the complete initial word.
The CRT also links a release-all fallback for leaked application ownership.


`04-pspsdk-template` is the original PSPSDK `template/elf_template/main.c`.
It uses the real PSPSDK headers unchanged and links its debug symbols from
`libvitamips_pspcompat.a`; hardware produced `[MIPS] Hello World`.

`05-controller` is the first callback-free variant of the PSPSDK controller
sample. ARM publishes through `sceCompatWriteSharedCtrl`; MIPS reads Sony's
shared-SRAM mailbox and commit word without a synchronous RPC. On hardware the
earlier transport completed 180 reads with `requests=0`, `bad=0`; the same
regression is retained for the SceCompat-backed implementation.

`06-display-vblank` initializes the PSPSDK debug framebuffer, waits for three
real Vita display VBlank pulses through the MIPS `sceDisplay` compatibility
layer, and prints the observed counter delta both on screen and to the ARM log.

`08-msfs` is the integrated filesystem regression. It mixes Newlib/stdio and
PSPSDK `sceIo*` calls, multichunk I/O, relative paths, metadata, directories,
`_fstat`, `ENOENT`, capacity `devctl`, rejected unknown `ioctl`, immediate async
completion and `C63/C6E` lifecycle. The trusted build also proves an explicitly
allowed native Vita path outside the virtual `ms0:` root.

`09-kermit-basic` isolates the MIPS-to-ARM direction: it publishes one constant
mode-5/channel-1 request and requires `sceCompatWaitAndGetRequest` plus
`sceCompatReturnValueEx` to complete the round trip.

`10-upstream-interrupt` isolates the direction proven by the original
TheOfficialFloW/VitaMips sample. The ARM calls `sceCompatInterrupt(1)` only
after the MIPS has installed its virtual handler; the MIPS must report
`upstream interrupt PASS`. It deliberately does not claim to test Kermit RPC.
Like every SDK sample, it relies on the CRT to initialize the runtime before
`main()`; application code must not call `vitamips_mips_init()` a second time.

`11-wavegen` starts from the oscillator used by PSPSDK's `audio/wavegen`
sample. Its first bring-up stage renders a 44.1 kHz stereo block in MIPS memory
and verifies `sinf`, `modf` and Newlib `%.2f` formatting before any audio
transport is introduced. It now reserves one PSPSDK-style channel and sends 64
successive blocks through Sony mode-5 command `0x3E4` to the Vita BGM port. The
callback-free loop deliberately precedes the unchanged `pspaudiolib` version.

`15-gu-triangle` is the first graphics conformance sample. It links PSPSDK's
real `libpspgu.a`, places a `GU_DIRECT` list plus its immediate vertices in
shared CDRAM and calls the ordinary `sceGuDrawArray` API. VitaMips implements
the `sceGe` queue boundary; ARM decodes the resulting PSP GE words and renders
through the GXM backend. Its current pattern contains opposite windings under
`GU_CCW` and two overlapping draws under `GU_GEQUAL`, so framebuffer pixels
prove culling, depth testing and depth writes rather than relying on visual
inspection alone. The explicit CDRAM list is a bring-up constraint until
visibility or staging for normal Allegrex RAM is implemented. The linked GE
module now opens that arena as KU0/KU1, GU records through uncached KU1 and the
application list reaches ARM without a publication copy; the printed
`direct`/`copy` counters guard that path.

`16-gum-indexed` keeps GUM on Allegrex, where PSPSDK performs its matrix work
and flushes model/view/projection state through ordinary GE commands before
calling GU. Four color vertices and six 16-bit indices form a rotated quad.
The ARM side decodes the persistent matrices and lowers the 3D vertex path to
a vitaShaRK-generated GXM shader; a captured-frame regression checks pixels
from both indexed triangles.

`17-gum-perspective` exercises the compact path instead of repeating the float
layout: a perspective GUM cube uses RGB565 colors, signed 16-bit positions and
8-bit indices. The host normalizer follows PSPSDK's member alignment and
converts the source layout to the canonical GXM stream while preserving the
original GE matrices and depth state.

`18-gu-primitives` and `19-gum-screen-primitives` cover the remaining PSP
topologies in through mode and after 3D projection. `20-gu-composite-layout`
proves PSPSDK alignment for UV + color + normal + position while the optional
stages are disabled.

`21-gu-texture` is the first complete texture path. Real PSPSDK GU emits an
unswizzled 8x8 RGBA8888 image plus U16 UVs for a sprite. ARM reconstructs its
PSP address and state, maps compatible shared CDRAM directly (with a persistent
staging fallback) and selects a vitaShaRK texture shader. Its hardware
regression checks all four exact color quadrants and both outside edges of the
sprite.

`22-gu-texture-formats` extends that regression to direct PSP 5650, 5551 and
4444 plus T4/T8 CLUT textures. `24-gu-texture-extended` covers the remaining
PSP storage formats: wide T16/T32 indices and compressed DXT1/DXT3/DXT5. Two
consecutive GU lists prove initial misses, unchanged-content hits and
invalidation after changing one published T16 padding texel outside the visible
width. The captured framebuffer must remain unchanged.

`29-gu-texture-swizzle` emits the real PSPSDK `sceGuTexMode(..., swizzle=1)`
contract and an 8x8 RGBA8888 image arranged in PSP 16-byte by 8-row tiles. The
portable codec and Vita staging path invert that layout. Hardware must produce
the same seven checked pixels and complete framebuffer SHA-256 as the linear
sample 21.

`30-gu-texture-mipmap` submits separate 64x64 red and 32x32 green PSP image
levels with `GU_NEAREST_MIPMAP_NEAREST`. ARM packs their independent addresses
and strides into a linear GXM mip chain. A magnified sprite must select red
level zero while a minified sprite selects green level one; the framebuffer
checker fixes both regions and their outside boundaries.

`32-gu-alpha-blend` emits the real PSPSDK alpha-test and blend registers. It
draws a half-alpha red sprite over an opaque blue sprite using
`GU_SRC_ALPHA/GU_ONE_MINUS_SRC_ALPHA`, then proves `GU_GREATER` rejects alpha
`0x40` and accepts `0xC0`. The capture checker fixes the blended RGB result,
both alpha-test regions and their surrounding background. The Vita regression
passes with a 264-byte list, five primitives, `sync=0` and framebuffer SHA-256
`92a4bb2ce817f687cf9a87e6bc9bd99a93bccad4e412c5969fca38e657297e14`.

`33-gu-alpha-mask` isolates the full PSP `ATEST` mask equation. With
`GU_EQUAL`, reference `0xff` and mask `0xa5`, alpha `0x5a` must disappear while
alpha `0xa5` must pass. This proves that both source alpha and reference are
masked, including non-contiguous bits in both nibbles. Vita passes with a
208-byte list, three primitives, `sync=0` and framebuffer SHA-256
`3b5b2ef1d625adb94b99a456ce8bf6ae98cb1ac4454c7e7299419128b9a2d50f`.

`34-gu-stencil` clears stencil to zero, writes one with `GU_REPLACE`, then
draws a larger sprite under `GU_EQUAL`. Only the written intersection becomes
green. Vita reports a 220-byte list, three primitives and `sync=0`; framebuffer
SHA-256 is
`f1ef1ca6d3c05a51bb3efa31f87f87715ce5e35bf76e5754f70cde258eed32c5`.

`55-gu-depth-targets` alternates two real `sceGuDepthBuffer` addresses four
times in one list. Each D16 target retains an independent depth winner, the
MIPS reads the exact `40000/50000` values back from eDRAM after GPU retirement,
and the framebuffer checker fixes both failed replacement draws.

`56-gum-homogeneous-clip` covers CPU-projected screen primitives crossing the
near/far planes or changing W sign. It proves clipped elements do not reject
valid siblings in one `PRIM`, and fixes the visible point, line, two sprites
and four outside regions by exact framebuffer pixels.

`23-gu-lena` is the visual real-asset test: at
build time it validates and extracts the 128x128 direct-16 TIM from the
adjacent SuperPSX checkout, then passes its pixel block to unmodified PSPSDK
GU as `GU_PSM_5551`. The default source is
`../../ps2/superpsx/tests/gpu/benchmark/lena.h`; override `LENA_SOURCE` when
the checkout lives elsewhere.
