# PSP GE backend

## GXM equivalents of GE list features

Surveyed against the installed VitaSDK `gxm.h`, vitaGL and Vita3K notes.
GXM has partial analogues of the GE list machinery, but none preserves GE
semantics, which is why VitaMips interprets lists in the decoder and emits
into the immediate context:

- `sceGuCallList` (CALL/RET) ~ deferred contexts plus
  `sceGxmBeginCommandList`/`sceGxmEndCommandList`/`sceGxmExecuteCommandList`.
  A GE CALL inherits the caller's register file and callee changes persist
  after RET; a GXM command list is self-contained, inherits nothing and
  leaves the immediate context state undefined afterwards. Usable later as
  a cache for hot self-contained sublists, never as a 1:1 lowering.
- Stall streaming (`sceGeListUpdateStallAddr`) has no public equivalent.
  GE is pull (GPU consumes application memory up to the stall); GXM is
  push (the driver emits the VDM control stream into ring buffers).
  `sceGxmMidSceneFlush` is the closest tool: it kicks accumulated vertex
  work mid-scene and could overlap GPU/CPU on long lists.
- SIGNAL/FINISH callbacks ~ `SceGxmNotification` (EndScene, MidSceneFlush
  and the Transfer functions): the GPU writes a value to an address and
  `sceGxmNotificationWait` blocks on it. They are passive fences; nothing
  in GXM invokes CPU handlers or pauses the stream like SIGNAL SUSPEND, so
  the MIPS event block plus queue emulation is required.
- List queue, `EnQueueHead`, `sceGeBreak/Continue`: no public equivalent;
  one implicit queue per immediate context plus the display queue.
- `sceGxmDrawPrecomputed` (precomputed vertex/fragment state) is the
  cheapest analogue of re-running a small GE sublist and the natural tool
  if hot repeated draws ever need CPU-cost optimization.

## Boundary

GU and GUM are not reimplemented RPC APIs. They are the PSPSDK user libraries
running on Allegrex. Their output is the canonical 32-bit PSP GE command
stream. VitaMips supplies the `sceGe*` device boundary and preserves queue,
stall, fence and callback semantics on MIPS.

Static analysis of Sony's `ge.prx` shows the traditional GE driver and MMIO
register bank, not a Kermit client. Consequently the VitaMips ARM receiver is a
new internal service, not a claim that Sony provides `kermit_ge`.

## Components

- `sdk/common`: GE opcodes, submit ABI, decoder state and host-testable parser.
- `sdk/mips`: PSP-compatible queue scheduler and Kermit doorbell client.
- `sdk/arm`: validation, address mapping and renderer-neutral draw events.
- `sdk/arm/vita/gxm`: GXM device, shared presentation, GE lowering and shader
  cache. The runner only wires this backend into the portable GE service.

Bulk display-list, vertex and texture data stays in shared CDRAM. The RPC only
identifies a list, its current stall and its fence. The first sample places the
list and its immediate vertices there deliberately. The current payload,
static data and heap at `0x88600000..0x88800000` alias shared CDRAM and are
visible after address normalization. Memory outside that linker range still
requires a proven mapping or explicit staging.

GU receives MIPS virtual addresses, not physical CDRAM addresses. The linked
GE module acquires the 512 KiB list arena with the CDRAM region manager during
startup and releases it during shutdown. Applications receive KU0
`0x08040000`; PSPSDK GU applies bit 30 and records through the real uncached
KU1 alias `0x48040000`. RPC descriptors normalize either alias back to physical
`0x08040000` before ARM maps it.

This follows the ownership boundary reversed in Sony's ME and audio wrappers:
the producer completes the buffer before sending a pointer-bearing request.
For application lists already written through the managed KU1 arena, a memory
barrier is sufficient and the MIPS layer sends the descriptor without copying
the words. `sceGuInit()` also submits a small internal list from the payload's
K0 data; range-based selection retains bounded K1 publication for that list
and for any future list outside the managed arena.

## Dynamic shaders

The backend generates Cg from a normalized GE state key. vitaShaRK loads
`ur0:data/libshacccg.suprx`, invokes SceShaccCg and returns a GXP program. The
backend copies the GXP before releasing compiler output, registers it with the
GXM shader patcher and caches both source key and registered program.
Compiler info, warnings and errors are forwarded to the VitaMips debug log at
the maximum vitaShaRK warning level whenever a cache miss invokes SceShaccCg;
warm-cache startup remains silent because it does not load the compiler.

The first key represents untextured 2D vertices with RGBA8888 color. The 3D
key accepts the same color/float-position layout and applies the persistent PSP
model, view and projection matrices as vertex uniforms. Later keys add
texture/CLUT mode, alpha test, fog, lighting and other state that genuinely
changes shader code. Blend, depth, stencil, cull and scissor remain native GXM
state where possible and must not cause shader variants unnecessarily.

### What a program costs

Fragment time follows shaded pixels times instructions, so each draw takes the cheapest
program that can honour it:

| Draw | Program | Instructions |
|---|---|---|
| No fog, flat | `ge_fast_plain` | 2 |
| No fog, texture with REPLACE or MODULATE | `ge_fast_replace`, `ge_fast_modulate` | 1 and 5 |
| The same with an alpha test | `ge_fast_*_alpha` | about 40 |
| Fog, or any other texture function | `ge_fragment`, `ge_texture_fragment` | 36 and 62 |
| Dither, colour test, logic, pixel mask, depth range, exact blend | `ge_sp_*`, generated per key | from 27 |

The rules that make this hold:

- `ge_fast_kind()` picks a fast program, and with RGB texture components only where
  nothing reads alpha: these programs take alpha from the texture.
- A generated program leaves out fog, the pixel mask and the generic texture function
  when its key doesn't need them. Each costs tens of instructions per pixel even when its
  result is unused.
- Dither reads a 4x4 repeating U8 texture at `wpos.xy/4`, which holds value + 128, one
  per matrix. It replaced a chain of comparisons (114 instructions down to 27 for a
  flat dithered draw). The extra quarter in the Cg keeps an exact multiple of the quantum
  from rounding below it.
- The alpha test rounds down to a step when the mask keeps only top bits, which is nearly
  always. Any other mask gets a generated program with the original bit-by-bit test.
- `vTexCoord.z` is 1 everywhere but `KEY_PROJECT`, so nothing else divides by it. That
  also makes the sample a plain one, which needs no dependent read.

Games cost the worker more than the GPU. In Crash Bandicoot's first level on SuperPSX, a list of about
1300 draws takes about 64 ms of ARM time, some 50 µs per draw, against an estimated 7 ms of GPU, so the
guest waits for the worker. A lighter phase, at 37 vertices per draw, spent 52 µs on each draw and 16 µs on
each palette load. A
`sceGuTexImage` flushes the texture cache, so every palette draw misses it and hashes its CLUT:
that path has to stay cheap. The cache rejects on address, CLUT and format before comparing whole
descriptors.

`razor/replay` in OpenRazor measures the result on the console. For one SuperPSX menu
frame at 222 MHz, VRAM scene and blit scene together went from 16.2 ms to 5.6 ms: 6.5 to
1.9 for the dithered fan, 3.0 to 1.3 for the colour-keyed text, 1.5 to 0.6 for the
background, and 2.5 to 0.4 for the blit's draws. `razor/cgcost.py` gives instruction
counts of a Cg source without a capture.

GUM remains the unmodified PSPSDK user library on Allegrex; it is not an ARM
service and it is unrelated to ARM NEON. Disassembly shows that
`sceGumDrawArray` updates dirty matrices through `sceGuSetMatrix` and then
tail-calls `sceGuDrawArray`. The emitted GE pairs are model `0x3a/0x3b`, view
`0x3c/0x3d`, projection `0x3e/0x3f` and texture `0x40/0x41`. Affine matrices
carry four float3 columns while projection carries all sixteen floats.

## Raster state reversed for phase 8.2

The command values and GU-side encodings below were checked against the MIPS
disassembly of the installed PSPSDK `libpspgu.a`; UOFW names are useful as an
index, but are not treated as the sole source of truth.

| GU operation | GE command(s) | Encoding/lowering |
| --- | --- | --- |
| region | `0x15`, `0x16` | inclusive `(x,y)`, 10 bits each |
| viewport | `0x42..0x47` | IEEE-754 value with the low byte omitted |
| offset | `0x4c`, `0x4d` | 12.4 fixed point |
| cull | `0x1d`, `0x9b` | enable plus face direction; native GXM cull |
| scissor | `0xd4`, `0xd5` | inclusive `(x,y)`, intersected with region |
| depth | `0x23`, `0xd6`, `0xd7`, `0xde`, `0xe7` | enable, range, function and inverted write mask |
| clear | `0xd3` around `PRIM` | flags in bits 8..10 plus a two-vertex sprite |

`sceGuClear` is not a hardware clear packet: PSPSDK enables `CMODE`, emits a
sprite with vertex type `0x0080011c`, and disables `CMODE` again. The decoder
therefore exposes clear as an ordinary draw event carrying the active clear
flags. The Vita backend derives the clear rectangle from the emitted vertices
(including the bands emitted by GU's fast-clear form) and lowers it to GXM
triangles, selecting color, depth and stencil writes independently. The
stencil reference is the alpha byte of the clear color, matching the packed
clear vertex emitted by GU for the currently supported RGBA8888 path.

The GE register file belongs to the service and persists between display
lists. Starting a list resets only execution-local state (`FINISH`, `END`, word
and primitive counters); it does not reset viewport, cull or depth registers.
This is covered by host regressions.

The service brackets each decoded list with backend begin/end callbacks. The
Vita backend owns the shared GXM mutex for that interval, lazily begins one
scene on the first draw, executes every clear and primitive in that scene, and
presents once when the list ends. PSP framebuffer blits use the same presenter,
surface and mutex, so framebuffer and GE output can coexist without maintaining
two GXM contexts.

PSP coordinates used by region and scissor are scaled exactly 2x for the
960x544 GXM surface. Transformed 2D vertices keep their PSP screen-coordinate
semantics in the shader. Viewport registers are decoded and the GXM mapping for
untransformed vertices is present, but accepting 3D vertex formats remains
phase 8.3.

### Depth-buffer addressing (ZBP/ZBW)

`sceGuDepthBuffer` emits the same pointer/width split PSPSDK uses for the
color target: `ZBP 0x9e` carries the low 24 address bits and `ZBW 0x9f`
carries the high address byte in bits 16..23 plus the stride in bits 0..15,
exactly mirroring `FBP 0x9c`/`FBW 0x9d`. The decoder now retains
`depth_address`/`depth_stride` in `VitaMipsGeRasterState` the same way it
retains `frame_address`/`frame_stride`, and they persist across list
boundaries like the rest of the register file.

The Vita backend maps those PSP-visible bytes directly as a GXM linear D16
surface. A ZBP/ZBW change is part of scene identity, ends the previous scene,
and binds a new descriptor over the mapped CDRAM address; forced load/store
preserves its contents across list boundaries, stalls and target switches.
Sample `55-gu-depth-targets` alternates A→B→A→B in one list. Vita reports
three target switches, six primitives, `520` bytes and `sync=0`; MIPS reads
back A=`40000/0` and B=`0/50000`, while both lower-depth replacement draws are
rejected. The six exact framebuffer probes produce SHA-256
`21c988488d55094adbaa721ba9bdd7a821332398b847ddc3e255b8d9c1ce04fd`.

GXM has no combined D16+S8 format. Stencil-only operation therefore retains
the private S8D24 surface, and a clear requesting both depth and stencil is
split into a color+depth D16 draw and a depth+stencil private mirror draw.
Sample 34 retains SHA-256
`f1ef1ca6d3c05a51bb3efa31f87f87715ce5e35bf76e5754f70cde258eed32c5`.
Framebuffer alpha and stencil are kept in step by draws; see "Stencil as framebuffer alpha".
Blocking `sceGeDrawSync(0)`/`sceGeListSync(qid, 0)` (and so `sceGuSync`)
return only after GPU retirement, not after decoding: the MIPS sends a
body-less SUBMIT flagged `VITAMIPS_GE_SUBMIT_GPU_WAIT` and ARM waits on the
fragment notification of the latest ended GE scene before replying. The
request is skipped when nothing reached the decoder since the last wait.
Sample 55 now reads its D16 bytes immediately after `sceGuSync`.

Sample `57-ge-gpu-sync` is the discriminating probe: one draw of 250
blended full-screen sprites, `sceGuSync`, then an immediate uncached read
of the centre pixel, three times with distinct final colours. On hardware
(2026-10-12) the previous decode-only sync returned in 6-8 ms and read stale
memory (`hits=0/3`); with the GPU wait each sync takes ~240 ms and reads the
final colour (`hits=3/3 PASS`). Sample 55 passes with its capture verifier.
The runner heartbeat reports blocking waits as `gpuw=N`.

## Fidelity rules

- Unknown or malformed flow-control commands fail the list; they are never
  silently treated as successful draws.
- Unsupported raster state is reported in telemetry and tests.
- `FINISH` and `END` are distinct events.
- A stall is a real execution boundary, not merely a list-size hint.
- PSP 480x272 and its address/stride rules remain the default contract.
- Native 960x544 rendering is an explicit VitaMips capability.

## Bring-up ladder

1. Offline decode of a synthetic list ending in `FINISH; END`.
2. PSPSDK GU clear and one untextured colored triangle in shared CDRAM.
3. Viewport/scissor and multiple primitives.
4. Indexed/3D vertices and GUM matrices.
5. Direct textures, CLUT, depth and blending.
6. Incremental stalls, callbacks and concurrent lists.

## Hardware regression

`15-gu-triangle` passed on Vita on 2026-07-15 using the real PSPSDK
`libpspgu.a`. vitaShaRK compiled both Cg programs dynamically, the decoder
consumed a 34-word/136-byte list (including GU's `JUMP` over three inline
vertices), GXM presented one triangle and `sceGuSync` returned
`PSP_GE_LIST_DONE`. The transport completed two requests with two responses,
zero timeouts and seven observed Kermit interrupts. `deploy.sh
15-gu-triangle` gates this trace on `GU list bytes=... PASS`.

After the GXM architecture split, phase 8.2 also executed on Vita on
2026-07-15. The expanded GU list reported `276` bytes and `sync=0`; ARM decoded
`69` words, consumed `51`, executed the clear plus triangle as two primitives
inside one GXM scene and presented once at list end. Both draw callbacks and
the service returned zero, with two Kermit responses, nine observed interrupts
and no timeout. Exact visual validation of the scissor/cull/depth result remains
separate from this successful execution trace.

## Frame capture regression

The GE sample writes the final shared scanout surface as a binary 960x544 PPM
to `ux0:data/VitaMips/ge-frame.ppm` after the list has presented. Capture takes
the same GXM mutex as framebuffer blits and waits for the GPU before reading;
it cannot observe a half-written scene. After the runner stops, retrieve it
with one bounded FTP connection:

```sh
./capture-frame.sh
```

Las capturas crudas de trabajo (`*.ppm` y `*.png` en la raíz) son artefactos
locales y quedan ignoradas por Git. La evidencia canónica de una regresión es
el verificador versionado, sus píxeles esperados y el SHA-256 anotado en este
documento. Cuando una captura sustituya a otra, debe conservar el nombre
canónico que espera `verify-*-frame.sh`; sufijos como `-fail`, `-regression` o
`-final` son sólo material temporal de diagnóstico. Una imagen ilustrativa que
merezca conservarse en el repositorio se añade explícitamente y se documenta,
como las capturas curadas de gpSP ya versionadas.

The first 2026-07-16 scissor capture has SHA-256
`5e783f745b22c287ea0158b3e8bd364e26e84959b2ada49ac3fec691e860ebce`.
All four corners are the clear color `RGB(8,16,24)`. On the bottom triangle
row, pixel `x=831` contains the interpolated triangle and `x=832` is the clear
color, proving the inclusive PSP scissor endpoint `415` scaled exactly 2x.

The completed phase-8.2 pattern emits two opposite windings while `GU_CCW` is
active, then disables culling and emits a red triangle at depth `49152`
followed by the same green triangle at `16384` under `GU_GEQUAL`. PSPSDK's
`sceGuFrontFace` disassembly confirms that `GU_CCW` becomes GE direction `0`,
meaning clockwise primitives are culled. With the direct D16 backend the
current Vita list is `512` bytes, executes five primitives and synchronizes
with result zero. Its interior cull/depth oracles remain exact; the direct-D16
path updates the complete capture SHA-256 to
`e5b94714d0aef6b28c01b304f88f89a903831695334a631018ea98f17f31bde7`.

`verify-ge-frame.sh` checks interior pixels without depending on antialiased
edges: the retained winding is cyan at `(240,160)`, its reversed counterpart
is clear color at `(720,160)`, and the overlap remains red at `(480,400)` even
though green was submitted later. The latter fails if depth testing, `GEQUAL`
mapping or depth writes are missing. `capture-frame.sh` runs this verifier
automatically after retrieval.

The KU-managed direct-list path remains active (`direct=1`); all four exact
framebuffer assertions and the MIPS uncached probes `ffe0/001f/1881` pass with
the D16 target. The one published copy is only libpspgu's internal K0
initialization list.

`22-gu-texture-formats` then reported `628` bytes, `sync=0`, `direct=1`, 157
decoded words, 111 consumed words and six primitives. All five direct/CLUT
formats used `shared-cdram`; its capture retained SHA-256
`6ff5e4daabaa05e2bf7655f77f4044421e6c6259dc0f461dd050df7604d08312` and all 21
exact framebuffer assertions. This proves that removing list publication from
the managed path did not regress the already zero-copy texture data path.

Keeping clear and draw in one asynchronous GXM scene also requires vertex
ownership until scene completion. The GE backend therefore allocates each draw
a distinct slice of a per-list vertex arena. Reusing offset zero caused the
following draw to overwrite the clear vertices before the GPU consumed them;
the framebuffer capture exposed that bug as a diagonal half-clear.

## Indexed GUM hardware regression

`16-gum-indexed` uses the installed `libpspgum.a` and `libpspgu.a` to emit an
orthographic projection, translated/rotated model matrix and one indexed 3D
draw. Its four RGBA8888/float-position vertices are referenced by six 16-bit
indices. The first hardware run exposed a matrix transpose as a collapsed
stripe; PSP matrices are column-major, so the Cg shader applies them using the
matching row-vector representation after uniform upload.

The corrected 2026-07-16 run reports a `356`-byte list, `89` words (`83`
consumed), two primitives including clear, `sync=0` and no Kermit timeout. The
capture SHA-256 is
`37bfcade0252911ac78500f38b3f6bb1fb7c4b7ab3f15df183e2830079a19dd3`.
Retrieve and verify it with:

```sh
VERIFY=./verify-gum-frame.sh ./capture-frame.sh ge-gum-indexed.ppm
```

The verifier checks background, rotated exclusion, pixels owned by each of the
two indexed triangles and their shared seam.

## Compact perspective hardware regression

PSPSDK lays out vertex members as weights, texture coordinates, color, normal
and position, aligning each present member to its scalar size and the final
stride to four bytes. VitaMips now walks U8/U16/F32 texture coordinates and
S8/S16/F32 normals to locate later members, and normalizes RGB565, RGBA5551,
RGBA4444 and RGBA8888 plus signed 8/16-bit or float positions. Compact 3D
integers use PSP's signed-normalized coordinate mapping; transformed 2D
integers retain screen coordinates. UV and normal payloads may be skipped only
while their stages are disabled. Weights and morphs remain rejected until
their matrices and blend state are implemented.

Reverse of PSPSDK `sceGuEnable`/`sceGuDisable` maps `GU_LIGHTING` to command
`0x17` and `GU_TEXTURE_2D` to `0x1e`. The decoder persists both enable bits.
The first lighting subset is described below. Texturing is accepted only by
the explicit subset described below; unsupported texture or lighting state
still fails the draw instead of silently producing an approximation.

`17-gum-perspective` draws a rotated cube from eight RGB565/S16 vertices and
thirty-six U8 indices under `sceGumPerspective`. The D16 regression on Vita
reports `408` bytes, executes clear plus one draw, returns `sync=0` and has no
Kermit timeout. Its six perspective/depth probes pass and capture SHA-256 is
`c79e2122ab6ae5ff4b0681792c6fdd51985860433ec1fd8e91a6dfad8c905b4e`.
The three visible faces and a depth-controlled center pixel are checked with:

```sh
VERIFY=./verify-perspective-frame.sh \
  ./capture-frame.sh ge-gum-perspective.ppm
```

`20-gu-composite-layout` validates the non-active-stage case with a 20-byte
PSPSDK vertex: texture S16 at offset 0, RGBA8888 at 4, normal S8 at 8 and
position S16 at 12. With texture and lighting disabled, Vita renders the color
triangle correctly. The hardware list is `180` bytes, `45` words (`39`
consumed), clear plus one draw, `sync=0` and no Kermit timeout. Capture
SHA-256: `48f9d7faf0e04aad5b829086a666af9e4abf2c42ecae7cb93910c305d1aa7c60`.

```sh
VERIFY=./verify-composite-frame.sh \
  ./capture-frame.sh ge-gu-composite-layout.ppm
```

## First direct-texture path

Disassembly of the installed PSPSDK `libpspgu.a` fixes the phase-8.4 command
contract: `sceGuTexImage` emits address `0xa0..0xa7`, buffer width/high address
`0xa8..0xaf` and log2 dimensions `0xb8..0xbf`; `sceGuTexMode` emits `0xc2`
and `0xc3`; filter, wrap and function are `0xc6`, `0xc7` and `0xc9`.
Texture scale/offset use float24 commands `0x48..0x4b`. VitaMips persists all
eight image levels even though the first backend path deliberately consumes
only level zero. `sceGuTexFlush` emits `0xcb`; its generation is already
tracked so a later persistent texture cache has an explicit dirty boundary.

The implemented subset is transformed 2D, direct and CLUT PSP formats, one
mip, nearest or linear min/mag filtering, repeat or clamp addressing and PSP
`MODULATE`/`REPLACE` with RGB/RGBA component semantics. U8/U16/F32 source UVs
are decoded into a backend-only canonical vertex; the public 16-byte
`VitaMipsGeVertexBasic2D` source layout remains ABI-stable. Sprite expansion
constructs the missing two UV corners as well as X/Y corners.

The backend can point GXM directly at compatible shared-CDRAM textures. A
distinct 2 MiB persistent GXM-mapped staging/cache arena remains as the safe
fallback for incompatible stride/alignment and for formats that require
transformation.
This preserves in-flight draw ownership. Transformed textures and palettes are
retained across completed lists in that arena and keyed by the complete PSP
descriptor plus fingerprints of source and CLUT bytes. Eviction only happens
at a list boundary before any cached texture is referenced by the new scene.

`21-gu-texture` uses the unmodified PSPSDK GU functions to draw an 8x8
RGBA8888 four-quadrant image as a two-vertex sprite. The 2026-07-16 Vita run
reports `220` bytes, `55` words (`49` consumed), clear plus one draw lowered
from `2` to `6` vertices, `sync=0` and no Kermit timeout. Framebuffer SHA-256:
`cba0e4af9e2079d744cd76b1c70d2a5231ac119522e590cd04344f261c0cae09`.

```sh
VERIFY=./verify-texture-frame.sh \
  ./capture-frame.sh ge-gu-texture.ppm
```

The verifier checks the untouched background, both sprite boundaries and
exact red, green, blue and yellow texels. It therefore catches missing UV
propagation, channel swaps, wrong address reconstruction and a shader that
merely returns vertex color.

## Direct 16-bit, CLUT and Lena

Reverse of PSPSDK `sceGuClutLoad` identifies `CBP 0xb0`, `CBPH 0xb1` and
`CLOAD 0xc4`; `sceGuClutMode` emits `CMODE 0xc5` as format, shift, mask and
CSA. The resulting index is `((texel >> shift) & mask) | (csa << 4)`, with
the low nibble first for T4. The portable decoder persists this contract and
the Vita backend accepts direct 5650/5551/4444 plus T4/T8 palettes in all four
PSP CLUT color formats. `CLOAD` is a six-bit count of 32-byte blocks, not a
format-independent entry count: one block contains 16 16-bit entries or eight
32-bit entries.

VitaSDK exposes exact native GXM storage for the direct PSP formats:
`U5U6U5_BGR`, `U1U5U5U5_ABGR`, `U4U4U4U4_ABGR` and
`U8U8U8U8_ABGR`. T4/T8 use native `P4_ABGR`/`P8_ABGR` indices and a 64-byte
aligned 32-bit GXM palette. Each raw index is transformed through PSP
shift/mask/CSA while building that small palette; only 16-bit CLUT entries are
expanded, never the indexed image. Texture rows still enter the per-list
staging arena until measured dirty tracking replaces the copy.

The first attempted native mapping used the tempting `RGB/RGBA` variants and
swapped or repartitioned PSP channels; the framebuffer regression caught it.
The corrected native path produces the same complete capture SHA-256 as the
canonical RGBA reference. `22-gu-texture-formats` checks 20 exact quadrant
colors, with T4 deliberately using a one-block 5650 CLUT and T8 an 8888 CLUT.
Its accepted capture SHA-256 is
`6ff5e4daabaa05e2bf7655f77f4044421e6c6259dc0f461dd050df7604d08312`.

```sh
VERIFY=./verify-texture-formats-frame.sh \
  ./capture-frame.sh ge-gu-texture-formats.ppm
```

The copy is avoidable for direct 5650/5551/4444/8888 and T4/T8 when the
SceCompat CDRAM mapping is also admitted by GXM, the PSP buffer width matches
the texture width and the source obeys GXM alignment. The direct path maps the
shared 8 MiB once, points the GXM descriptor at the original MIPS allocation
and retains staged palettes plus an automatic fallback. It is enabled by
default and can be disabled for diagnostics:

```sh
VITAMIPS_SAMPLE=22-gu-texture-formats VITAMIPS_GE_ZERO_COPY=0 ./build.sh
```

This path was validated on Vita on 2026-07-16. All five images in sample 22
reported `path=shared-cdram`, the list completed six primitives with `sync=0`,
all 21 framebuffer assertions passed and the complete SHA-256 remained
`6ff5e4daabaa05e2bf7655f77f4044421e6c6259dc0f461dd050df7604d08312`.
The first run covered immutable payload data. A second hardware run builds the
5650 texture dynamically in MIPS `.bss`, calls the PSPSDK-compatible
`sceKernelDcacheWritebackRange`, then samples those same bytes directly from
GXM. It retains all 21 assertions and the same complete hash. This follows
Sony's `sysmem/start.S`: 64-byte lines, Allegrex `cache 0x1a` for writeback and
`0x1b` for writeback/invalidate. As on PSP, the application owns synchronization
and must publish mutable CPU-written textures before GE consumes them.
The same dynamically generated texture was then run with
`VITAMIPS_GE_ZERO_COPY=0`; the staged fallback also retained the full hash.

T16/T32 necessarily emit compact P8 indices; DXT necessarily rewrites and
swizzles blocks. Their persistent generation cache avoids repeating those
transformations when source data has not changed. PSPSDK's `sceGuTexMode` and
`sceGuTexImage` both emit `TFLUSH`, so ignoring the flush counter would be
incorrect: VitaMips re-fingerprints the source and CLUT after every event and
only accepts a hit when the descriptor and content remain equal.

`23-gu-lena` consumes the original 128x128 type-2 TIM in SuperPSX rather than
a duplicate asset. `tools/extract_lena_tim.py` validates the TIM at build time
and emits a private header under `build/generated`; MIPS then points
`sceGuTexImage(GU_PSM_5551)` at the image block. On Vita the list is `260`
bytes, `65` words (`51` consumed), clear plus one sprite, `sync=0` and no
Kermit timeout. Capture SHA-256:
`8495795c1fcc1af4af7c4c8e3d3d8865a9e99605d169e11595ca6882b1542bcf`.
The hash remains identical after moving Lena from CPU-expanded RGBA to native
GXM 5551, covering 16,384 real texels under linear filtering.

```sh
VERIFY=./verify-lena-frame.sh ./capture-frame.sh ge-gu-lena.ppm
```

The verifier fixes both image boundaries and representative hat, face,
feather, mirror and lower-image pixels, so it detects stride, orientation,
format and filtering regressions.

## Wide CLUT and compressed PSP formats

PSP T16/T32 are indices, not direct colors. GXM has no public P16/P32 sampler,
so the
backend applies the PSP shift/mask/CSA expression while copying one output
byte per texel, assigns the at-most-256 reachable entries to P8 and builds a
native 32-bit GXM palette. This preserves indexed sampling and reduces the
source by 2x/4x instead of expanding it to RGBA.

The apparent holes around the VitaSDK base-format declarations were checked
on hardware rather than named by inference. With `VITAMIPS_GE_FORMAT_PROBE=1`,
`sceGxmTextureInitLinear` accepts P4 `0x94000000` and P8 `0x95000000`; they
then return `SCE_GXM_ERROR_INVALID_TEXTURE_PALETTE_POINTER` until a palette is
set and validate successfully afterwards. Candidate values `0x96000000` and
`0x97000000` both fail initialization with `SCE_GXM_ERROR_INVALID_VALUE`, the
same result as the unrelated `0x93000000` hole. `0x98000000`, known U8U8U8,
validates without a palette and rejects setting one. Thus the gaps are
reserved/invalid through the public GXM ABI, not evidence for usable P16/P32
formats. Furthermore a GXM texture descriptor has no PSP CLUT shift, mask or
CSA fields, so simply sampling a wider index would not implement Sony's PSP
contract even if a private format existed.

DXT1/DXT3/DXT5 remain compressed as GXM UBC1/UBC2/UBC3. PSP places selector
bits before the 565 endpoints and places DXT3/DXT5 alpha after the color
block, unlike standard BC storage. GXM compressed textures additionally use
a Morton-swizzled block grid. The portable codec performs those two bounded
block transformations; it never decodes texels. GXM is initialized through
the extended VSH entry point and uses the same explicit UBC descriptor path
as vitaGL because the public linear initializer rejects UBC descriptors.

`24-gu-texture-extended` exercises T16 with shift 4, T32 with shift 8 and all
three compressed formats. The 2026-07-16 Vita run reports a `616`-byte list,
`154` words (`108` consumed), six primitives, `sync=0` and no timeout. Its 21
exact framebuffer assertions pass and the complete capture SHA-256 is
`6ff5e4daabaa05e2bf7655f77f4044421e6c6259dc0f461dd050df7604d08312`.

```sh
VERIFY=./verify-extended-texture-frame.sh \
  ./capture-frame.sh ge-gu-texture-extended.ppm
```

The cache regression submits two consecutive real GU lists. The first
generates all five transformed resources. Before the second, MIPS changes and
publishes one T16 padding texel outside the visible 8x8 width. T16 must miss by
content while T32 and the three DXT resources hit despite new `TFLUSH` sequence
numbers. Hardware reported exactly `hits=4 misses=6 resets=0`. Both lists
synchronized with zero, and the unchanged visible capture kept all
21 assertions plus SHA-256
`6ff5e4daabaa05e2bf7655f77f4044421e6c6259dc0f461dd050df7604d08312`.

## PSP texel swizzle

The installed PSPSDK `samples/gu/blit/blit.c` supplies the producer-side
reference: `swizzle_fast()` walks 16 source bytes across eight rows before
advancing to the next tile. Disassembly of `libpspgu.a` confirms that the
fourth `sceGuTexMode` argument is encoded in `TEXMODE` and followed by
`sceGuTexFlush`. VitaMips implements the exact inverse in the portable texture
codec rather than inferring a Vita-native layout.

Swizzled direct 5650/5551/4444/8888 and T4/T8/T16/T32 sources currently take
the persistent staging path. Their byte stride must be a multiple of 16 and
their height a multiple of eight, matching the PSP tile contract. Swizzled
DXT is rejected explicitly until its combination of texel swizzle and PSP
compressed-block order has a source-backed contract; it is not silently
treated as linear. Swizzled mip chains remain a separate combination to
validate.

`29-gu-texture-swizzle` uses unmodified PSPSDK GU to submit an 8x8 RGBA8888
texture composed of two PSP tiles. The 2026-07-16 Vita run reports `220` bytes,
`55` words (`49` consumed), two primitives, `sync=0` and no timeout. The seven
pixel assertions pass and the complete capture is bit-identical to linear
sample 21, SHA-256
`cba0e4af9e2079d744cd76b1c70d2a5231ac119522e590cd04344f261c0cae09`.

```sh
VERIFY=./verify-texture-frame.sh \
  ./capture-frame.sh ge-gu-texture-swizzle.ppm
```

## First PSP mip chain

Disassembly of PSPSDK fixes the remaining state contract. `sceGuTexLevelMode`
emits `TLEVEL 0xc8`: mode in the low bits and a signed bias in units of 1/16
in bits 16..23. `sceGuTexSlope` emits float24 `TSLOPE 0xd0`. Both are now
persisted in the portable GE state. `sceGuTexImage` continues to provide each
level as an independent PSP address, buffer width and logical size.

GXM instead consumes one contiguous chain. The ARM adapter stages each direct
PSP level in order, using the minimum eight-texel row storage found in vitaGL's
production linear mip allocator, then initializes one GXM texture with the
real level count. The layout calculation is portable and unit-tested for both
large and sub-eight-pixel levels. Source fingerprints cover every PSP level,
including its padding.

The first deliberately bounded subset is unswizzled direct
5650/5551/4444/8888, automatic LOD, zero bias and the four PSP mip minification
filters. GXM point/linear min filtering follows bit zero; PSP nearest versus
linear interpolation between mip levels maps to the GXM mip filter. CONST,
SLOPE, non-zero bias, CLUT/DXT mip chains and swizzled mip chains are rejected
rather than approximated.

`30-gu-texture-mipmap` submits a red 64x64 level zero and green 32x32 level one
through unmodified PSPSDK GU. On Vita it reports `240` bytes, `60` words (`54`
consumed), `sync=0`, one cache miss and no timeout. A magnified sprite samples
red while a 4x-minified sprite samples green, proving that GXM did not silently
ignore the second level. All eight framebuffer assertions pass; complete
SHA-256:
`b2a1915d2422914fb6bdbde360f33d0f12b03ef2c9f8bcf5eb5cd8a2788d2133`.

```sh
VERIFY=./verify-mipmap-frame.sh \
  ./capture-frame.sh ge-gu-texture-mipmap.ppm
```

The post-change extended-format gate also retained `hits=4 misses=6 resets=0`,
`sync=0/0`, all 21 pixel assertions and SHA-256
`6ff5e4daabaa05e2bf7655f77f4044421e6c6259dc0f461dd050df7604d08312`.

## 3D texture coordinates and texture matrices

Disassembly of the installed PSPSDK `libpspgu.a` fixes the mapping state:
`sceGuTexMapMode` emits `TMAP 0xc0`, with map mode in bits 0..1 and projection
source in bits 8..9; `sceGuTexProjMapMode` updates those projection bits.
`TSHADE 0xc1` carries the V light in bits 0..1 and U light in bits 8..9. The
portable decoder persists all four fields.

The GXM backend now has a distinct textured-3D vertex program. It applies the
PSP model/view/projection matrices to position and leaves texture varyings for
perspective-correct GPU interpolation. Direct coordinates use PSP
scale/offset. Matrix mode selects either object position or raw UV as its
source, multiplies the affine PSP texture matrix, scales S/T and carries Q to
the fragment shader for the projective divide. Normal-based projection and
environment mapping remain rejected until the matching normal and lighting
state exists; they are not approximated with zero normals.

`31-gum-texture-3d` submits two real GUM triangle strips: direct UV on the
left and `GU_TEXTURE_MATRIX + GU_UV` on the right, using the PSP test matrix
that produces constant Q=1. The 2026-07-16 Vita run reports a `548`-byte list,
`137` words (`131` consumed), `sync=0`, draw state `texmap=0/0` then `1/1`,
and no timeout. Both perspective panels retain all four exact texture
quadrants. Complete capture SHA-256:
`87b89ed6f42877f3fed0c50f7a70705153c1853b1d4d76c102256b89628421ba`.

```sh
VERIFY=./verify-texture-3d-frame.sh \
  ./capture-frame.sh ge-gum-texture-3d.ppm
```

## Primitive topology hardware regression

PSPSDK defines seven GE topologies: points, lines, line strip, triangles,
triangle strip, triangle fan and sprites. The Vita backend retains the native
triangle topologies, expands line strips into segments, and follows the PSP
screen-space rules for 2D points, lines and sprites. A point covers the unit
rectangle from `(x,y)` to `(x+1,y+1)`. A line becomes the one-pixel biased quad
used by the PSP software-transform reference. A sprite takes two diagonal
corners but copies color and Z from the second vertex into all four generated
corners. Incomplete line/triangle/sprite groups discard their trailing vertex,
matching GE behavior.

Sony expands points, lines and sprites after projection; mixing object X/Y
before a perspective matrix would look plausible but be wrong. VitaMips now
has a portable model/view/projection and viewport stage for these 3D forms,
then feeds its output into the same verified through-mode lowering. Generated
screen quads disable culling because PSP culling does not apply to points,
lines or rectangles. Triangle lists, strips and fans remain on the native
shader 3D path, where GXM clips them. CPU-projected points, lines and line strips
are clipped homogeneously against near, far and positive W before screen expansion.
Rectangles are not clipped: as PPSSPP's `gpu/clipping/guardband` shows on a PSP, one
with a vertex behind the camera or outside the screen range is dropped whole. Clipped
line strips become independent pairs so removed
spans are never reconnected, and a rejected element no longer discards valid
siblings from the same `PRIM`. X/Y clipping remains native raster
region/scissor work. Sample `56-gum-homogeneous-clip` combines a visible and
negative-W sprite pair, near-crossing line/sprite and inside/outside points.

`18-gu-primitives` emits clear plus all six previously missing forms through
the real PSPSDK `libpspgu.a`. The 2026-07-16 Vita run reports a `272`-byte list,
`68` words (`62` consumed), seven primitives, `sync=0` and no Kermit timeout.
Points and lines are expanded to 24/12 vertices, line strip to 18, and the
two-vertex sprite to six triangle vertices. The hardware capture SHA-256 is
`5693e1e201be39b3683303c0278b8f7e31bd00fed200c48b60d61c56d63afdb8`.
Verify points, one-pixel line coverage, strip/fan interiors and the sprite's
second-vertex color with:

```sh
VERIFY=./verify-primitives-frame.sh \
  ./capture-frame.sh ge-gu-primitives.ppm
```

`19-gum-screen-primitives` exercises the post-projection path with real GUM
perspective and view matrices. It enables culling deliberately, emits three
points, a line, a line strip and a sprite whose diagonal vertices have
different object-space Z values. The resulting rectangle therefore proves
that corner mixing happens after the perspective divide. The clipping
regression reports a `444`-byte list, five primitives, `sync=0` and no Kermit
timeout. Every existing pixel oracle remains exact; independent clipped line
segments update the full capture SHA-256 to
`5ec41a2e5f17a99ff6359583770b83d702f8c5965ce21881d5a773aeb8c66c84`.

```sh
VERIFY=./verify-screen-primitives-frame.sh \
  ./capture-frame.sh ge-gum-screen-primitives.ppm
```

## Alpha test and blend

Reverse of PSPSDK `libpspgu.a` establishes the producer contract: enable bits
use GE commands `ABE 0x21` and `ATE 0x22`; `sceGuAlphaFunc` packs
function/reference/mask into `ATEST 0xDB`; `sceGuBlendFunc` packs operation and
factors into `BLEND 0xDF` plus the two fixed colors at `0xE0/0xE1`.

GXM blend state is immutable fragment-program state. VitaMips therefore
creates a patched fragment program through
`sceGxmShaderPatcherCreateFragmentProgram` and caches it by textured/3D/alpha
shader variant and blend descriptor. ADD, SUBTRACT, REVERSE_SUBTRACT, MIN and
MAX plus PSP factors 0..5 map exactly. Ordinary color blending preserves the
destination alpha channel because PSP framebuffer alpha is stencil.

`GU_FIX` (factor 10) carries an arbitrary constant in `FIXA`/`FIXB`. GXM has
no constant-color blend factor, so exactly the representable constants map:
`0x000000` to `ZERO` and `0xffffff` to `ONE` — which covers plain additive
(`Cs + Cd`) and blender-replace, the dominant real uses. The blend cache is
keyed on the mapped GXM factors so both fixed variants get distinct
programs. Any other fixed constant, the 2x source/destination-alpha factors
(6..9) and `GU_ABS` still fail the draw rather than approximate; they need
a shader path. `38-gu-blend-fix` layers an additive ONE/ONE green sprite and
a ONE/ZERO red sprite over a blue base with exact cyan/blue/red pixel
checks. Its hardware run passes (`bytes=244`, `sync=0`) and presents the
expected result; archiving the exact verifier capture remains pending.

## Fog contract

Disassembly of the installed PSPSDK fixes the producer contract:
`sceGuFog(near, far, color)` emits fog color `0xCF` (24-bit), `0xCD` with
the float24 of `far` and `0xCE` with the float24 of `1/(far - near)`; the
`sceGuEnable` table maps `GU_FOG` to enable command `0x1F`. The portable
decoder persists all four registers. The fog factor these registers imply
is linear in eye depth — 1 at `far - 1/slope` (near) and 0 at `far` — but
is now lowered in the transformed 3D vertex shaders, both textured and
untextured. The vertex shader computes the factor from view-space Z and the
fragment shader mixes RGB while preserving alpha; through-mode outputs a
constant factor of 1 and therefore ignores fog as the PSP does. Sample
`44-gum-fog` validates equal-size white panels at near=3, midpoint=6 and
far=9. Hardware produces white, the exact 5650 midpoint `0x8482ff`, and blue,
with `sync=0`, four primitives and capture SHA-256
`2eb49ba7319912414efff98f00a0abedc417de94299fd2e9aa64687d2a0f01e9`.
Sample `45-gum-texture-fog` covers the textured path with a four-color 8888
texture. At the midpoint its yellow, red and green texels become the exact
5650 blue-fog mixtures `0x848284`, `0x840084` and `0x008284`; at far every
quadrant is blue. It passes on hardware with `596` bytes, `sync=0`, four
primitives and capture SHA-256
`c95d5c051f0c6a84733bba3cbcaa414cb4e6010a4a783fb5db955a5c9fb71f2b`.

## Directional, point, spot and specular lighting subset

PSPSDK disassembly fixes the core lighting register contract: light enables
are `0x18..0x1b`, color-material and model colors are `0x53..0x58`, global
ambient is `0x5c/0x5d`, light type is `0x5f..0x62`, positions are
`0x63..0x6e`, spot directions are `0x6f..0x7a`, point/spot attenuation
coefficients are `0x7b..0x86`, spot exponents are `0x87..0x8a`, spot cutoffs
are `0x8b..0x8e`, and ambient/diffuse/specular light colors are `0x8f..0x9a`.
The portable state now persists those registers, and canonical vertex decode
retains S8/S16/F32 normals rather than only skipping their input bytes.

The hardware-backed lowering intentionally starts with 5650 triangle
primitives, model emissive/ambient/diffuse, global ambient and up to four
directional, point or spot diffuse lights, with or without a texture. The
vertex shader transforms and normalizes the normal. Directional lights compute
`max(dot(N,L),0)`; point and spot lights derive L and distance in view space
and multiply diffuse by the saturated
`1/(constant + linear*d + quadratic*d*d)`. Spot lights then apply
`pow(max(dot(spotDirection,L),epsilon), exponent)` inside their cutoff and zero
outside. All three combine fixed or vertex-driven ambient/diffuse material
colors. The textured 3D route passes that result as the primary color, so the
existing `MODULATE` texture function multiplies the texel by the lit material
without changing `REPLACE`. Sample
`46-gum-directional-light` exercises
factors 1, `sqrt(1/2)` and 0. Vita produces `e72021`, `ad2021` and `212021`,
with `572` list bytes, four primitives, `sync=0` and capture SHA-256
`dbe125e0dfd7127527688372d17ee918230dc284b70d16554581490270f04b76`.
Re-running sample 44 after this shader change preserves its prior fog capture
bit for bit. Sample `47-gum-multi-light` adds red +Z and green +X lights; its
four panels produce `b51010`, `10b210`, additive `848210` and ambient-only
`101010`. The list is `664` bytes, five primitives, `sync=0`, and capture
SHA-256 is
`084f15449c04d8630a9e6b417e3929ae793960d90c5926cc51c579aaa90fc7ed`.
Sample 46 retains its exact prior capture under the four-light shader.
Sample `48-gum-point-light` changes light 0 between constant `4/3`, linear
`0.5*d` and quadratic `(16/81)*d*d` attenuation while keeping `dot(N,L)=1`.
Vita produces the exact 5650 pixels `a51010`, `731010` and `421010`, matching
factors 3/4, 1/2 and 1/4. The list is `608` bytes, four primitives, `sync=0`,
and capture SHA-256 is
`595068775b042373b806ef4e66331b6a3efbe50091662a49a612b7b1150d89cb`.
Re-running sample 47 after this shader extension preserves its prior capture
bit for bit.

Sample `49-gum-spot-light` covers cone exponent and cutoff. Its left panel is
inside the cone with exponent zero and produces full diffuse `d61010`; the
middle panel uses exponent 2 and produces the deterministic horizontal falloff
`841010`, `7b1010`, `731010`; the right panel is outside cutoff 0.9 and keeps
only ambient `101010`. It passes on Vita with `644` bytes, four primitives,
`sync=0` and capture SHA-256
`9fb00c089c6dc84f692a73083d56fb4e696315ad41df4e51d62f60c50e32cf80`.
After this extension both sample 48 point lighting and sample 47 four-light
directional rendering retain their prior exact SHA-256 captures. Keeping the
spot pow base above zero is required: vitaShaRK's generated code returns NaN
for `pow(0,0)`, and multiplying that by a zero non-spot selector does not
remove the NaN.

Sample `50-gum-texture-light` covers the combined route with an RGBA8888
four-quadrant texture and directional diffuse lighting. The front-facing panel
produces the exact 5650-derived RGB pixels `0000e7`, `e7e300`, `e70000` and
`00e300`; the panel with its normal reversed receives only ambient and produces
`000021`, `212000`, `210000` and `002000`. It passes on Vita with `568` bytes,
three primitives, `sync=0` and capture SHA-256
`87677a46db0cbf71ef67edbcefe7fbfda2b5e4aa97ce478649daf36d7a0c887c`.
The same enlarged textured vertex shader preserves sample 31 with lighting
disabled and sample 45 texture+fog bit for bit; the latter retains SHA-256
`c95d5c051f0c6a84733bba3cbcaa414cb4e6010a4a783fb5db955a5c9fb71f2b`.

Disassembly of `sceGuSpecular` adds material power register `0x5b` as a
float24. `sceGuLight(..., GU_DIFFUSE_AND_SPECULAR, ...)` selects light
computation kind 1, while `sceGuLightMode` writes `0x5e`: single-color adds the
specular component to the primary vertex color before texturing; separate mode
carries it independently and adds it after the texture function. The shader
uses the PSP half vector `normalize(L + (0,0,1))`, raises `max(dot(N,H),0)` to
the material power and applies the same point/spot attenuation as diffuse.
The exact opposite light/view vector uses the PSP-compatible `(0,0,1)`
normalization fallback instead of producing NaN.

Sample `51-gum-specular` covers both vertex programs and the texture ordering.
With power 2 it produces half red `840000` for an untextured normal whose Z is
`sqrt(1/2)`. A full highlight inside the primary color becomes `210000` after
modulation by a `202020` texel; separate-specular produces `ff0000`, and the
angled separate case returns `840000`. It passes on Vita with `728` bytes,
five primitives, `sync=0` and capture SHA-256
`602c6f3be0a3d31beec02186862ee239f6065d0605ebb37d19d30fba35d9aa18`.
After the change, sample 47 untextured diffuse, sample 50 textured diffuse and
sample 21 2D texture preserve their exact prior captures.

Per-light ambient uses the same point/spot attenuation and cone factor but is
independent of the surface normal. Light computation kind 2 implements
`GU_POWERED_DIFFUSE`: it raises the clamped diffuse dot product to the material
specular power, with the PSP rule that a non-positive power produces one.
Sample `52-gum-light-components` fixes both additions. Its back-facing panel
still receives blue per-light ambient `0000ff`; a normal with Z=`sqrt(1/2)`
produces ordinary red diffuse `b50000` and powered diffuse `840000` at power 2;
the textured powered case becomes `100000` after gray modulation. Vita reports
`756` bytes, five primitives, `sync=0` and capture SHA-256
`a07de0d9c79e1fb2a4653a4517fd6c0a3802039215edbea68fac83b3900f4659`.
Sample 51 preserves its exact specular capture after this extension.

Lighting alpha follows the PSP material pipeline rather than copying vertex
alpha unconditionally. The primary alpha is global ambient alpha multiplied by
material alpha; when ambient color-material is enabled, vertex alpha replaces
the fixed material alpha. This result then reaches alpha test, texture-alpha
combination and blending normally. Sample `53-gum-material-alpha` makes the
otherwise invisible 5650 alpha observable through SRC_ALPHA blending: global
half alpha times fixed half material alpha blends red over blue to `4200bd`,
while global half times vertex quarter alpha produces `2100de`. Vita reports
`508` bytes, three primitives, `sync=0` and capture SHA-256
`6b3a8381a72fda5c262563f113660a0e186383d80f1f49a809639397321831f5`.
Sample 52 retains its exact capture with the new alpha uniforms.

Point/spot lights with negative, non-finite, all-zero or excessively large
attenuation coefficients fail explicitly. Spot direction must be nonzero and
cutoff is restricted to `[0,1]`. Lines/sprites, other framebuffer formats,
and non-triangle lighting remain explicit draw failures.
Normals are transformed by the inverse transpose of the combined model-view
3x3 basis. The CPU normalizes that basis before forming its cofactors, avoiding
overflow while preserving the direction that the vertex shader normalizes.
This accepts invertible non-uniform scale and shear; singular and non-finite
model/view bases remain explicit draw failures. Sample `54-gum-normal-matrix`
distinguishes the old and new transforms with a normal `(sqrt(1/2),0,
sqrt(1/2))`: the baseline diffuse is `b50000`, an X scale of two produces the
corrected `2/sqrt(5)` result `e70000`, and the textured path modulates that to
`180000`. Vita reports `640` bytes, four primitives, `sync=0` and capture
SHA-256
`d112b955f6f42c6baf3e874a61a8551549416fb4fb4421b0e04588a3e0f9e582`.
Samples 52 and 53 retain their exact captures after introducing the shared
normal-matrix uniform.

Alpha test is performed on the fragment's rounded 8-bit alpha and supports all
eight PSP comparisons and every 8-bit mask. ARM converts the mask into eight
bit-value weights and masks the reference before upload. The shader extracts
the alpha bits in two `float4` groups and takes their weighted sum, reproducing
`alpha & mask` without integer bitwise instructions. The portable test exhausts
all 65.536 alpha/mask pairs. This replaces an oversized scalar bitwise variant
that vitaShaRK compiled but that made the GXM service unstable. Alpha-enabled
shaders remain separate, keeping existing draws on the verified base fragments.

`32-gu-alpha-blend` passed on Vita with a `264`-byte list, `66` words (`60`
consumed), five primitives and `sync=0`. The backend observed the exact
`blend=ADD/SRC_ALPHA/ONE_MINUS_SRC_ALPHA` draw followed by two alpha-enabled
draws. The capture fixes RGB `(128,0,127)` for the 50% blend, preserves the
background under rejected alpha `0x40`, accepts green with alpha `0xC0`, and
has SHA-256
`92a4bb2ce817f687cf9a87e6bc9bd99a93bccad4e412c5969fca38e657297e14`.

Reproduce the hardware gate with:

```sh
./deploy.sh 32-gu-alpha-blend
VERIFY=./verify-alpha-blend-frame.sh \
  ./capture-frame.sh ge-gu-alpha-blend.ppm
```

`33-gu-alpha-mask` isolates a non-contiguous mask. `GU_EQUAL` uses reference
`0xff` and mask `0xa5`: alpha `0x5a` disappears while alpha `0xa5` passes,
proving that both fragment alpha and reference are masked across both nibbles.
The Vita run reports a `208`-byte list, `52` words (`46` consumed), three
primitives and `sync=0`. Its framebuffer SHA-256 is
`3b5b2ef1d625adb94b99a456ce8bf6ae98cb1ac4454c7e7299419128b9a2d50f`.

```sh
./deploy.sh 33-gu-alpha-mask
VERIFY=./verify-alpha-mask-frame.sh \
  ./capture-frame.sh ge-gu-alpha-mask.ppm
```

## Stencil

PSPSDK emits `STE 0x24` for `GU_STENCIL_TEST`, packs function/reference/mask
into `STEST 0xDC`, and packs fail/depth-fail/depth-pass operations into the
three bytes of `SOP 0xDD`. VitaMips maps the eight comparison functions and
KEEP/ZERO/REPLACE/INVERT/INCR/DECR directly to the GXM S8 stencil surface.
Stencil clear uses the PSP clear color's alpha as its reference value.

`34-gu-stencil` clears stencil to zero, writes value one with REPLACE inside a
small sprite, then submits a larger green sprite under EQUAL one. Hardware
leaves green only in the written intersection: `220` list bytes, `55` words
(`49` consumed), three primitives and `sync=0`. Framebuffer SHA-256:
`f1ef1ca6d3c05a51bb3efa31f87f87715ce5e35bf76e5754f70cde258eed32c5`.

```sh
./deploy.sh 34-gu-stencil
VERIFY=./verify-stencil-frame.sh ./capture-frame.sh ge-gu-stencil.ppm
```

This proves native test and operation ordering, but PSP framebuffer alpha and
stencil physically share storage. Vita currently keeps S8 stencil separate
from color alpha. Synchronizing writes between them remains necessary before
claiming faithful `DST_ALPHA` after stencil operations or 5551/4444 stencil
resolution.

## Display-list flow control and callbacks

Disassembly of the installed PSPSDK `libpspgu.a` fixes the producer
contract. `sceGuCallList` (call mode 0) emits `BASE ((list >> 8) & 0xf0000)`
followed by `CALL (list & 0xffffff)`; finishing a `GU_CALL` context emits one
bare `RET 0x0b000000`. `sceGuSignal(a, b)` emits
`SIGNAL ((a & 0xff) << 16) | (b & 0xffff)` plus `END`, and appends
`FINISH; END` when the first argument is 3. Sony's `_sceGeListInterrupt`
(uofw `ge.c`) dispatches on bits 16..23 — so PSPSDK's first argument is the
behavior selector and the second is the payload delivered to the signal
handler as `signalCmd & 0xFFFF`. GU's call mode 1 instead splits the callee
address across `SIGNAL_CALL 0x11` and its `END`; that software path and the
other signal behaviors remain rejected, never approximated.

The GE core has exactly two return-address/origin register pairs
(`RADR1/RADR2`, `OADR1/OADR2` at `0xBD400110..`), which is why Sony's driver
implements deeper nesting with a software stack behind `SIGNAL_CALL`. The
portable decoder therefore implements a depth-2 hardware CALL stack. A third
nested `CALL` does nothing and the list carries on after it, as PPSSPP's
`gpu/callstack/depth` test shows on a PSP, and a bare `RET` does nothing too. `RET` restores the caller's `OFFSET` register together
with the return address, matching the saved `OADRn` pair.

`CALL`, `RET` and `JUMP` targets that leave the submitted range resolve
through a backend callback: the ARM service normalizes the GE address to a
CDRAM offset, maps a bounded 1024-word window and invalidates exactly that
window; the decoder re-resolves at the first unconsumed word when a callee
outlives its window. A stall between `SIGNAL` and its mandatory `END` leaves
the SIGNAL unexecuted (`STALLED`), and a SIGNAL not followed by `END` fails
the list, as Sony's handler logs `bad signal sequence` in that case.

`SUSPEND` and `CONTINUE` signals are recorded in list order into a shared
`VitaMipsGeEventBlock` (signal words plus FINISH id) that MIPS passes by
CDRAM offset in `args[3]` and ARM writes back after decoding. The MIPS queue
delivers `signal_func(payload, arg)` per event and `finish_func(finish_id,
arg)` from the block instead of rescanning the list, which is what makes
FINISH inside called lists correct.

## Incremental stall execution

A stall is a real execution boundary: the decoder records the GE address of
the first unexecuted word (`stall_pc`) and a later segment resumes exactly
there through `VitaMipsGeExec.resume_pc`, with the register file, CALL
stack and `OFFSET` carried over. The ARM service keeps one execution
context per PSP queue id; the submit word marks continuations in bit 16 and
a continuation whose queue or list offset does not match the stalled
context is rejected as a protocol desync instead of restarting the list.

On MIPS, `sceGeListUpdateStallAddr` consumes newly granted words
immediately, in strict enqueue order across queues — exactly like the GE,
where a stalled head blocks the lists behind it. PSPSDK's
`sendCommandiStall` updates the stall right after `sceGuSignal`'s
SIGNAL/END pair, so a `SUSPEND` handler runs after its own span and before
any command the application records afterwards — the faithful ordering.
Each span executes exactly once, so its signals are delivered right away
even when the list has not finished; `FINISH` still fires on completion.

At a stall the Vita backend closes the open GXM scene without presenting
and releases the shared mutex so framebuffer blits can interleave; resuming
reopens the list without resetting the per-list vertex arena (earlier
segments may still be in flight) and forbids texture-cache eviction for the
remainder of the list. Consecutive scenes on the same surface preserve its
contents, and the single present still happens at list end.

A resumable client additionally sets `break_on_suspend`: the decoder stops
the segment right after a `SUSPEND` SIGNAL/END pair and returns
`SUSPENDED`, the MIPS queue runs the handler and immediately resumes the
same grant. This preserves Sony's exact ordering — the handler runs before
any word after the pair executes — even for signals in the middle of a
fully granted list, not only at GU's stall boundaries. `CONTINUE` signals
keep executing within the segment, matching the driver, which resumes
execution before invoking the handler. Resuming exactly at the stall
boundary reports the stall instead of resolving one-past-the-end memory.

## Queue control

Sony's `sceGeBreak`/`sceGeContinue`/`sceGeListEnQueueHead` contract (uofw
`ge.c`): `sceGeBreak(0)` pauses the active list and returns its id, twice
returns `SCE_ERROR_ALREADY`, mode 2 returns `SCE_ERROR_INVALID_MODE`, and
`sceGeBreak(1)` resets the whole queue. `sceGeContinue` resumes a paused
head, returns `SCE_ERROR_ALREADY` when it is not paused and 0 on an empty
queue. `sceGeListEnQueueHead` requires the active head to be paused
(otherwise `SCE_ERROR_INVALID_VALUE`), inserts the new list at the head in
the paused state and requeues the previously paused head behind it — so a
`sceGeContinue` is always needed to release a head-inserted list. Enqueuing
a list address that is already pending fails with `SCE_ERROR_BUSY`.

VitaMips implements this on the MIPS queue: a paused list refuses spans and
blocks the strict enqueue order behind it, head insertion takes an order
key below the paused head, and stall grants to a paused list accumulate
without executing until continue. The unstalled (`stall == NULL`) list scan
now also skips SIGNAL/END pairs, because only a bare `END` terminates a
list; an END paired with a SIGNAL resumes execution.

`37-ge-queue` validates the contract headless with hand-built arena lists
(SIGNAL CONTINUE + FINISH + END each): break/continue/head return codes,
no execution while paused, duplicate-address rejection, and the callback
order `B1,B2,A1,A2` proving that the head-inserted list B runs before the
earlier-enqueued A after continue. It passes on hardware after the ARM boot
wait was extended (`dfddae6`).

`36-gu-signal-stream` proves the ordering end to end with unmodified PSPSDK
GU: the first segment draws a red triangle and raises `SIGNAL SUSPEND
0x66`; the handler rewrites a `.bss` vertex buffer from magenta to cyan and
publishes it with `sceKernelDcacheWritebackRange`; the continuation segment
then draws that buffer and `sceGuFinishId(0x88)` completes the list. A cyan
triangle in the capture proves the handler ran between the two spans —
magenta would mean the list executed in one batch after the callback. The
PASS gate additionally requires `sync=0`, signal id `0x66`, finish id
`0x88` and at least three Kermit spans (init list plus two segments). The
hardware run passes and presents the cyan result; archiving the exact
`verify-signal-stream-frame.sh` capture remains pending.

`35-gu-call-list` records a real `GU_CALL` list once, then submits a direct
list with clear, a red caller triangle, `SIGNAL SUSPEND 0x51`, the
`sceGuCallList` callee drawing a green triangle, `SIGNAL CONTINUE 0x52`, a
blue triangle after the `RET`, and `sceGuFinishId(0x77)`. The PASS gate
checks both signal ids in order, one finish callback with id `0x77` and
`sync=0`. Host regressions cover in-root CALL/RET, resolver windows with
forced refreshes, depth overflow/underflow, malformed and stalled signal
pairs, and the service-level event block. The hardware run passes and
presents correctly; archiving its exact frame capture
(`verify-call-list-frame.sh`) remains pending.

## Stencil as framebuffer alpha

On a PSP, framebuffer alpha is the stencil. GXM keeps a separate plane, so the
backend moves values between them with draws:

- Stencil to alpha is one pass sampling the plane and writing only alpha. It runs
  at the end of a list and before anything reads that alpha: a blend using
  destination alpha, the framebuffer sampled as a texture, or a transfer.
- Alpha to stencil runs when a stencil scene starts on a plane that does not hold
  this framebuffer, and a full stencil clear skips it. A shader cannot write stencil,
  but to the GPU the linear plane is only bytes, so one scene renders the alpha into
  it as a `U8_R` colour surface. The CPU never waits or reads the framebuffer. Earlier
  routes cost more at 480x272: one discard pass per bit about 18 ms, uncached reads
  23 ms, and a cached NEON copy about 4 ms, which became 18 ms at 960x544.
- 5551 keeps the top bit and reads back as 0 or 255. 4444 keeps the top nibble and
  reads back doubled, so stencil draws in those formats reload before comparing.
- 5650 has no alpha: the test still runs against zero and writes are dropped.

INCR and DECR step the bits a format keeps: 5551 saturates to 0 or 255, and 4444 moves
by a nibble. Each such draw reloads the plane first, so a dedicated program can read the
step back from it.

Measured on a Vita in 8888 with sample 67, as time per list:

| Surface | Plain list | Stencil after a clear | Stencil with a load |
|---|---|---|---|
| 480x272 | 1.2 ms | 5.2 ms | 5.2 ms |
| 960x544 | 2.4 ms | 14.6 ms | 9.6 ms |

These times include a `sceGuSync` per list, so they are the worst case. At 960x544 a
load now costs less than the clear sprite that would skip it. `sceGuClear` stops at
480x272, so that surface takes a clear sprite in the same 16-bit vertex format, or
the load is not skipped.

## Known limits of the GE backend

Every GE command is decoded. These still differ from a PSP:

- `PCE` is stored and has no effect, which matches Sony's path under Adrenaline in a 4-way
  test with culling on and off; see `docs/ge-on-adrenaline.md`, milestone 0.
- A transfer through the `0x04200000` or `0x04600000` mirror lands in plain order here, and in
  the depth layout on Sony's path, at PPSSPP's formula's offsets. It goes with keeping depth
  linear: a transfer into depth through a mirror ends up where a depth test reads it. Only
  a transfer into colour memory through a mirror differs, and sample 65 expects plain order.
- With the clip flag on, Sony's path clips triangles at the near plane only and draws past the
  far one. Triangles with the flag off and a vertex out of range drop whole, as there.
- Depth is stored linearly, so `sceGeEdramSetAddrTranslation` only stores its value.
  On a PSP the value and the colour format pick where each depth pixel lands, and the
  `0x04600000` mirror undoes that for an 8888 target at the default `0x400`. `0x04200000` shows the
  16-bit layout, so it doesn't there (measured on Sony's path). PPSSPP measured the layout (`GPU/Common/DepthSwizzle.h`, exp8-10 and exp88), and
  the same path confirms its offsets; it applies it only in its software renderer, and its GPU
  renderers keep depth linear, like this backend. A linear depth buffer shows through
  `0x04600000` what a PSP shows. What differs is anything that reads depth memory without it, or draws colour over it to fill depth, such as
  the player's shadow in Silent Hill: Origins.
- Antialiased textured lines use their normal UVs. PPSSPP's own code calls its model
  for them wrong, so it was not copied. Plain 3D textured lines interpolate UVs linearly
  on screen, where the GE is perspective correct.
- Lines light one pixel per major-axis step, but their end pixels do not follow the GE's
  diamond rule exactly.
- A texture over the render target sees earlier draws, through a scene break. PPSSPP
  measured two things this does not reproduce: a texture within the GE's 8 KB cache keeps
  what it first read until TEXFLUSH, and a primitive reads its target as it was before it.
- Only fixed blends and other special programs compute the GE's truncating terms. Blends
  GXM does natively round as GXM does, up to a level off. Signed blend factors can differ in
  the last bit.
- Fixed-program lighting and fog follow the GE's formulas in float, so results can differ
  by a level from its integer arithmetic. Spot directions with infinity or NaN are not
  sanitised.
- Dither is skipped on 8888 and in clear mode, where PPSSPP says the GE still applies it.
- A morphed and weighted vertex reads its weights from the first frame. Formats without UVs
  or normals take defaults, where the GE carries the last values, as PPSSPP's GPU renderers do.
- Triangles past the 4096 guard band are clipped by GXM, where the GE would drop them.
- A patch grid holds 32768 vertices; a bigger one costs that draw.
- A list with no stall is measured by walking to its first END, following forward JUMPs
  over inline data. A backward JUMP, or a CALL whose list holds the END, is not followed.
- GXM samples strided textures with clamp and a single filter only. Repeat or
  different min and mag filters are staged as a copy, logged as
  `GE strided texture copied`.
- A block transfer whose rectangles truly overlap is a CPU copy, walking rows from
  the top through the GE's four 16-byte slots, as PPSSPP fitted on a PSP (exp219 and
  exp220, 562 of 570 cases exact). A shift right under 64 bytes reads what it just
  wrote. The other transfers use the GPU, and one running past the end of eDRAM wraps
  to its start.
- `sceGuTexImage` cannot express 1024: its mask turns it into a bad size. Sample a
  512 window of a wider surface instead.

Shaders can ship precompiled: `tools/pull-shader-cache.sh` copies what the console has
compiled into `runner/vita/shadercache`, the VPK carries it as `app0:shadercache`, and GE
init preloads every variant found there or in the console's cache, so no draw stalls the
worker on first use. A variant nobody has drawn yet still compiles at runtime.

Probes: `64-gu-fragment-ops`, `65-ge-flow-transfer`, `66-gu-texture-modes` and
`67-ge-stencil-alpha`.
