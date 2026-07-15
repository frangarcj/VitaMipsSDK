# PSP GE backend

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
- `runner/vita`: GXM lowering, program patcher, presentation and shader cache.

Bulk display-list, vertex and texture data stays in shared CDRAM. The RPC only
identifies a list, its current stall and its fence. The first sample places the
list and its immediate vertices there deliberately. The current payload,
static data and heap at `0x88600000..0x88800000` alias shared CDRAM and are
visible after address normalization. Memory outside that linker range still
requires a proven mapping or explicit staging.

## Dynamic shaders

The backend generates Cg from a normalized GE state key. vitaShaRK loads
`ur0:data/libshacccg.suprx`, invokes SceShaccCg and returns a GXP program. The
backend copies the GXP before releasing compiler output, registers it with the
GXM shader patcher and caches both source key and registered program.

The first key represents untextured 2D vertices with RGBA8888 color. Later keys
add texture/CLUT mode, alpha test, fog, lighting and other state that genuinely
changes shader code. Blend, depth, stencil, cull and scissor remain native GXM
state where possible and must not cause shader variants unnecessarily.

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
