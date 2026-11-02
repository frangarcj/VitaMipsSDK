# GE on Adrenaline: design

Status: proposal, 2026-11-03. Milestone 0 is done (see "Milestone 0 results"); the rest is based on
reading source and binaries, so every claim is marked:

- **Read**: seen in source or in a binary's import table.
- **Reported**: another project states it, and we have not reproduced it.
- **Unknown**: not established. Each one has a milestone that settles it.

The aim is unmodified PSP games on a Vita, rendered by our GXM backend at 1X and then
2X (960x544).

## Recommendation

Build route A, with the game running natively under Adrenaline and GE lists rendered by
our backend on ARM. Reach it in stages that keep the game running at every step:

1. Run our samples under stock Adrenaline as a reference.
2. Copy the game's lists to ARM while Sony's path keeps drawing, and compare frames. This
   needs Sony's driver alive, so here the module loads as a plugin and patches syscalls.
3. Replace `ge.prx` for games, and keep Sony's for the XMB and POPS, gated on application
   type like the `ge_2.prx` swap.

The replacement is the target, because every GE client then goes through one path:

- Kernel callers such as `mpeg` and `kermit_display` stay in order with the game's lists.
  With a syscall hook they would drive the other GE, and nothing orders the two.
- No route can be missed. The lazy stall path in usersystemlib is an example.
- It needs no plugin hook, and it owns the interrupt and suspend handling.

The cost is implementing all 52 exports, and `kermit_display`'s own GE lists, with no Sony
path left to fall back on. Hence the plugin stage first: same module code, loaded differently.

The syscall hook is the only thing this shares with GePatch, and only as scaffolding. GePatch
rewrites the game's lists and memory on the game's CPU and leaves drawing to Sony's path. This
design edits nothing and draws with our own backend on ARM.

2X is the hard part of any route, not rendering. At 2X the framebuffer memory stops
being the true copy, and the CPU's reads of it cannot be trapped.

## The four routes

| | A: our backend under Adrenaline | B: PPSSPP GPU with real MIPS | C: A plus PPSSPP's framebuffer logic | D: improve GePatch |
|---|---|---|---|---|
| Game CPU | Native 333 MHz; lists parsed on ARM | Same if it can boot | Same as A | Native, minus 8-16 ms per frame of parsing in heavy scenes (reported) |
| Who draws | GXM | GXM, through a new `thin3d` backend | GXM | Sony's existing path, unchanged |
| Render to texture | Sees raw state, so it can be done properly | Yes | Yes | Dropped: targets of other pitches go to a sink and sampling draws are removed (read) |
| Colour at 2X | 8888 | 8888 | 8888 | 565 only: 2 MiB of VRAM holds 960x544 colour and depth only that way (read) |
| Effects | Shaders, filters, higher scales | Same | Same | None it can add |
| Firmware | Sony's, via Adrenaline | Needs a MIPS-side kernel, or it becomes A | Sony's | Sony's |
| Licence | GPLv3 | GPLv3, taking PPSSPP under its "or later" | GPLv3 | GPLv3 forks |
| First playable | Far | Furthest | Far | Already plays some games |

**B** is the weakest. PPSSPP's kernel emulation, timing and memory map own the CPU in
its design. Removing them to run the real MIPS leaves a GPU layer plus a new kernel, or
route A with a much larger GPU layer. Your instinct against it holds.

**C** is realistic as ideas reimplemented in our code, with PPSSPP as the behavioural
reference. That is what this design does in the 2X section. Its thin3d-bound code would not
move as it stands, so reimplementing is the practical choice, not a licence one.

**D** works today for some games and is the baseline to beat. Its problems are
structural:

- It edits lists and through-mode vertices in the game's own memory, guessing from values
  (a coordinate of 480 becomes 960). Reused lists therefore need a restore layer, and the
  double-patch guard only works for vertex types with padding.
- It runs on the game's CPU.
- Nothing is gated by title, and its authors report crashes, black screens and missing
  cutscenes.

D's colour limit comes from VRAM. Slim PSPs have 4 MiB of eDRAM, 2 MiB of it on by
default (`sceGeEdramSetSize(0x400000)`, gated on the Tachyon version in uOFW). At 960x544,
8888 with 16-bit depth needs 2.99 MiB, so 4 MiB would fit it, display copy aside; 565 would
leave 2 MiB for textures, which D now reads slowly from RAM. The Vita's driver refuses it (see
"Milestone 0 results"), so this limit of D's stays. A does not need it, since its surfaces are not
in VRAM.

A also has real disadvantages against D: it is far more work, and it has no evidence yet
of running a commercial game. D is worth keeping as a source of knowledge (see "What we
reuse").

## What is known

### Who renders today

Sony's `ge.prx` is a plain MMIO driver with no Kermit imports, and ScePspemu has no GE
renderer (read). Adrenaline's glossary says PSP mode uses real hardware for the GPU
(reported). A GePatch fork's author infers the opposite. **Unknown**, and milestone 0
settles it. `docs/ge.md` used to state flatly that the Vita has no GE to probe; that
holds for our bare-metal runner at most.

If it is real hardware, the console can measure things we assumed needed a PSP, such as
`PCE` and the depth layout.

### Getting in

- Syscall patching: `sctrlHENPatchSyscall` on `sceGeListEnQueue`, `EnQueueHead`,
  `ListUpdateStallAddr`, `EdramGetAddr`, `EdramGetSize` and `sceDisplaySetFrameBuf`
  (GePatch `main.c:817-831`, read). Kernel importers are untouched.
- Module replacement: Pentazemin tries `ms0:/__ADRENALINE__/flash0<name>` before the
  btcnf copy of every boot module (`init_patch.c:56-61`, read). That maps to
  `ux0:data/PSPEMUCFW/`, so dropping `flash0/kd/ge.prx` there needs no rebuild of
  Adrenaline. The `ge_2.prx` swap beside it is gated on application type (`init_patch.c:34-43`).
- What depends on `ge.prx`: `kermit_display` (7 `sceGe_driver` imports), `kermit_power`,
  `popsman` and `pops` (POPS also writes `0xBD40010C` directly), and `mpeg` (import
  tables, read). The module is reloaded at every PSP reboot.
- Export contract for a replacement: `sceGe_user` with 18 functions and `sceGe_driver`
  with 34, same NIDs and library versions.

### Reaching memory from ARM

`ScePspemuConvertAddress` strips segment bits and maps PSP `0x08000000-0x0BFFFFFF` to
ARM `0x70000000-0x73FFFFFF`. PSP VRAM sits in the last 2 MiB of that window
(`SCE_PSPEMU_VRAM 0x8BE00000`, read). `0x04200000` and up map to ARM `0x74000000`, where
Adrenaline reads its 512-pitch frame. That address is a separate block filled by LCD DMA, so this part
of the conversion is only arithmetic: a PSP access to `0x04200000` lands in lower eDRAM.

**Conflict:** a disassembly by our research agent says ARM sees VRAM through that window.
Fevzy's GePatch fork says PSP RAM is visible and VRAM is not. Milestone 1 settles it.

Adrenaline already builds a vita2d texture directly over converted PSP memory
(`menu.c:506`, read), so the GPU can **read** it from this process. **Unknown:** whether
`sceGxmMapMemory` will take it READ|WRITE. Our 1X model depends on this.

### GXM inside ScePspemu

- Sony's ScePspemu initialises GXM with a 16 MiB parameter buffer, display queue depth 2.
  Adrenaline draws through vita2d in the same process every vblank (read).
- CDRAM belongs to vita2d and ScePspemu, and taking it stops vita2d starting
  (`gerender.c:214`, reported). So our GPU memory comes from main memory, or from PSP RAM.
- `libshacccg` does not load here, with error `0x8002D0F3` (reported). Our shader
  compilation at runtime would not work. See "Shaders".
- Fevzy's fork has a prototype GXM renderer in this process, with no lighting, fog or
  render to texture, fed by a `ge_tap.prx` that is not in the repo (read). It is evidence
  that the arrangement can work, but we have not seen it run.

### The channel

Adrenaline uses Kermit requests, a shared struct at PSP `0xABCDE000`, the
`sceCompatInterrupt` virtual interrupt towards MIPS, and taiHEN hooks on SceCompat
imports (read). Mode 15 is Adrenaline's worker, 14 carries PocketStation and 3 is MSFS.
Modes 0-2 look unused (inferred, not confirmed).

## Architecture

```
 Game (native MIPS)              ARM, inside ScePspemu
 ------------------              ---------------------
 sceGe_user syscalls  --ring-->  GE worker
   (patched)         doorbell      sdk/common decoder + GXM backend
 ge_shim.prx         <-virtual--   retire, signal, finish
   callbacks, sync   interrupt
 sceDisplaySetFrameBuf ------->  scanout quad, or Adrenaline's native texture
```

### MIPS side: `ge_shim.prx`

New code, kernel mode, loaded as a plugin for the tap and then as `/kd/ge.prx`.

- Lists are not copied or parsed. EnQueue and stall updates put a descriptor (list
  address, stall, context) in a ring and ring a doorbell. ARM reads the words from
  memory. This is where A beats D: no walking on the game's CPU.
- Today's `pspcompat_ge.c` does not carry over as it stands. These must change:
  - **Callbacks run from `sceGe*` calls, not an interrupt.** A game waiting on a
    semaphore its finish callback sets, with no further GE call, would hang. They must
    run from the virtual interrupt's handler, up to Sony's 16 slots, with interrupt
    safety and K1 pointer checks throughout.
  - The list length comes from scanning for END. ARM must pull with its existing
    `resolve` instead, because games put data inline.
  - States and semantics: PAUSED, `sceGeDrawSync(0)` blocking on stalled lists,
    `sceGeBreak` modes, `sceGeSaveContext` while busy, list ids, and more than 8 live
    queues (the ARM side allows 8 contexts).
  - Spin waits become semaphores, and `printf` goes.
- Also hook `sceGeListUpdateStallAddr_lazy` in usersystemlib: `ge.c:427-460` shows that
  route exists.

### ARM side

`sdk/common` and the portable service move unchanged. New host glue provides the service
callbacks, the transport and a monotonic clock. Files in `sdk/arm/vita/src` tied to the
runner (`platform.c`, `host.c`, GXM init in `device.c`) get a ScePspemu variant:

- Own `SceGxmContext`, no `sceGxmInitialize`, no `sceGxmVshInitialize`.
- A `taiHEN` module injected into PSPEMUCFW. Start with a fork of isage's Adrenaline,
  which is the maintained one. Split out later if hooks allow.
- Address changes, since we emulate eDRAM at `0x08300000` today: `VITAMIPS_GE_EDRAM_PSP_ADDR`,
  `vitamips_ge_edram_address`, `vitamips_guest_ram_offset`, the hole (`0x0a000000`), and
  `shared_contains`. The RPC passes an offset from `0x08000000`, so it needs full addresses.
  User RAM is up to 64 MiB under Adrenaline, against our current window.
- Suspend and savestates: `sceGxmFinish` and an ack on the way down. Savestates capture PSP
  RAM but not ARM state, so after resume drop the texture cache and re-derive GE state from
  the context in RAM.

### Shaders

`libshacccg` is out, if the report holds. All programs must be baked. Fixed programs are
finite. `ge_special.c` generates variants by key, so:

1. Build a tool on the runner that enumerates reachable keys and writes the pack with our
   existing `shader_disk_cache`.
2. At runtime a missing key draws with the nearest fixed program, logs the key, and counts
   as a gap to add to the pack. This is a safety net, not a feature.

Whether the key space is small enough is unmeasured, and it is the main risk here.

### Display

1X: scan out zero-copy, as `host.c` does today. Adrenaline's path needs care: it reads
`0x74000000`, and with filter "Original" Sony's path presents.

2X: draw 960x544 ourselves and tell Adrenaline to stay out, as its native display
(`menu.c:506,749`) does. Vblank timing remains Sony's.

## 2X

Scale at the viewport transform and uniforms (`ge_begin_scene`, the `ge_scene_width`
uniform, clips), never by rewriting vertices. Through-mode coordinates go through the same
uniforms, so the guessing GePatch needs disappears.

Each framebuffer address gets a private surface at 2X. This is PPSSPP's virtual framebuffer
idea, reimplemented small. Its readers today are all in the backend: `flush_for_read`,
transfers, direct texture from framebuffer, the stencil plane, D16 depth, CLUT load, scanout
and capture.

**Memory-true fallback.** Render 2X privately, and resolve down into 1X memory when
something may look:

- at `sceGeDrawSync` and `sceGeListSync`,
- before a transfer or CLUT load that touches it,
- for a texture that reads the surface but does not match it exactly.

A game reads the framebuffer on the CPU after a sync, so this catches nearly all of them
without a resolve per list. Games reading without a sync (Syphon Filter reads depth after
END) need a per-title forced resolve. A failure then costs 1X quality, not corruption.

**CPU and Media Engine writes** into a framebuffer, such as video, cannot be trapped: the
Allegrex has no TLB, only 256 KiB block protection. At `sceDisplaySetFrameBuf`, compare a
sparse checksum of 1X memory against the last resolve. If it changed, memory wins for that
frame. GePatch's movie fork found cutscenes hard, and its heuristic can hang, so test this
early.

**Compatibility table.** PPSSPP's `compat.ini` has 930 titles, and these groups overlap:

| Group | Titles | For us |
|---|---|---|
| Framebuffer staleness (`IntraVRAM`, `ForceEnableGPUReadback`...) | 351 | Mostly avoided at 1X, where memory is true; a texel-exact few still need a 1X surface |
| Scale-specific (`ForceLowerResolutionForEffectsOn` 61, `SpriteBorderFix` 57...) | 173 | Exactly what 2X hits |
| CPU, HLE, timing, IO | 394 | Avoided by native MIPS |

Expect a table of our own, roughly 90-200 entries. That figure is an estimate, as the
overlap per title was not checked. Offer per-title 1X as the universal escape.

## What we reuse

- From GePatch: list walking semantics, `getVertexInfo`, how `screenValue` maps, its video
  hooks, and the finding that present can go through ARM. Its guard-band, UV-inset and LOD
  fixes exist because of the path it renders through, and should disappear for us; check
  LOD at 2X.
- From PPSSPP: behaviour as a reference, and its measured GE facts.
- From Adrenaline: injection, address conversion, native display, and savestate events.

## Milestones

Each one tests the riskiest thing left, and stops the project cheaply if the answer is no.

| # | Milestone | Answers | Stop if |
|---|---|---|---|
| 0 (done) | Samples 64-68 as EBOOTs under stock Adrenaline, reading pixels back, plus the 4 MiB eDRAM probe | Who renders; our semantics against Sony's path; `PCE`; depth layout; whether 4 MiB exists | Nothing stops here; it improves everything after it |
| 1 | ARM module in ScePspemu: own GXM context, draw a fixed list from PSP RAM into PSP RAM and VRAM, beside vita2d | Can GXM map PSP memory READ\|WRITE; VRAM visibility; baked shaders; context coexistence | No write mapping and no copy path at usable cost |
| 2 | Tap: plugin copies game lists to ARM, Sony's path still draws, ARM decodes and renders off-screen, compare frames | Decode cost on ARM, channel latency, real list content, reject rate. No risk to the game | ARM cannot keep up at 1X |
| 3 | Replacement `ge.prx`, 1X, one 2D game then one simple 3D game | Callbacks and sync with real games; frame time | Timing cannot be matched |
| 4 | Private 2X surface and resolve, in sample 67 first, then those games | Resolve cost, the checksum heuristic | Resolve cost does not fit a frame |
| 5 | Effects-heavy games: DiRT 2, Burnout Dominator, Motorstorm, Danganronpa, plus one with video | Whether the fallback holds | Then keep 1X plus filters for those titles |

## Milestone 0 results

Run 2026-11-02 on the console, with the probes and logs in the sibling `ge-prx` repository
(`m0/`, `results/`). The kernel-only half of `tools/ge-psp-probe` could not work from an EBOOT, so
those questions moved to a kernel module there.

**Who renders: the GE here behaves as real hardware.** PPSSPP's `pspautotests` GE suite, whose expected
output is "preferably from a real PSP", runs as built: all 113 tests with an `.expected` reproduce it.
112 match in text, and `commands/blocktransfer` differs only in one `[x]`/`[r]` flag. 26 of 28 reference
images match in RGB, and the other two differ only outside the visible 480 pixels, in the debug text
holding the test's path. This covers `signals/*`, `ge/*`, `clipping/*`, `exact/*`, `filtering/*`,
`texfunc/*` and `transfer/*`, among others. The results are in `ge-prx/results/autotests`, and
`ge-prx/m0/autotest.py` runs them. The other signs agree:

- 1000 full-screen 8888 sprites take 393.6 ms, 331 Mpixel/s: 2 pixels per clock at 166 MHz.
- During that list `HW_GE_LISTADDR` advances steadily and `HW_GE_EXEC` reads 1, on a driver with
  no Kermit imports. Idle, every GE register reads the same stale value, which looks like a
  gated clock (inferred).
- eDRAM mirrors reorder real memory, at the addresses PPSSPP measured (below).

So this console is the reference we thought needed a real PSP. Samples can run on both paths.

**Samples on Sony's path.** 107 of 110 checks agree with our backend, and 64, 66 and 67 pass. The
exceptions, with where the pixels really went:

| Check | Sony's path | What it means |
|---|---|---|
| 68 `no-clip-past-plane` | Clipping off, a triangle with a vertex past z +-1 in clip space is dropped whole: -1.0 draws, -1.01 doesn't, +1.5 doesn't. Clipping on: clipped at -1, not clipped at +1.5 | The backend drew it: fixed, on the CPU, only for draws with the flag off |
| 65 `mirror-transfer` | A transfer through `0x04200000` or `0x04600000` lands reordered, all 256 words exactly at PPSSPP's depth layout offsets for the 16-bit and 32-bit layouts | Not a bug: the mirrors expose the depth layout, and the backend keeps depth linear. Known limit |
| 65 `immediate-sprite` | Only prim 7 continues a primitive, and the sample sent 6 twice, so nothing was drawn. With 7 the sprite draws, and `primitives/immediate` matches too | Sample and decoder were wrong, because the decoder continued on a repeated type: fixed |
| 65 PAUSE | The list stops at the next FINISH, where the handler runs, and stays paused (state 4) for as long as measured, 500 ms, until `sceGeContinue`. It then runs to the FINISH after. `END`'s low byte, a stall and a finish callback change nothing | The sample's list had one FINISH, so Continue ran it off the end. Our backend paused at the signal itself: fixed, and it reports 4 |
| 65 `sceGeGetMtx` | Returns the 24-bit registers, a float without its low byte (`ge/get`) | The backend returned floats: fixed |
| 65 `sceGeEdramSetSize` from user mode | `0x8002013A`, since the function is kernel-only | Check removed from the sample |

Reading the `signals/pause` expected output is misleading: `checkpoint("Continue: %08x", sceGeContinue())` makes the call before printing, so `ge_finish` appears above the line for the Continue that caused it.

**Questions the backend had left open:**

- Depth: with translation `0x400` (the default) and an 8888 target, each value sits exactly at
  PPSSPP's formula's offset and reads back linearly through `0x04600000`. `0x04200000` shows the
  16-bit layout, so it doesn't there.
- `PCE` (`0x26`) changes nothing in a 4-way test with culling on and off. Patch facing doesn't
  affect culling either; only the control points' winding does.
- eDRAM: `sceGeEdramGetHwSize` says 2 MiB, and `sceGeEdramSetSize(0x400000)` returns `0x80000104`,
  from a branch Sony added for the Vita (Tachyon `0x00F00000`), not uOFW's check. The size comes from a
  hardware register, `popsman` lost the real PSP's request for 4 MiB, and ARM lays out exactly 2 MiB. So
  GePatch's colour limit stays. `ge-prx/docs/edram-size.md` has the evidence, and a riskier probe that
  would switch the mode on anyway, not run because this design doesn't need it.

**Still open.** A kernel thread calling the driver's enqueue, with list and vertices in kernel RAM,
froze the whole PSP side. The same list from user RAM through the user call runs. Which of the
two differences matters is untested. Also, the SDK's `libpspge_driver` carries user and old NIDs,
none of them the kernel library's, so kernel code must look GE functions up by their real NIDs.

16 functions are kernel-only (`sceGeEdramSetSize`, `sceGeGetReg`, `sceGeSetCmd`, breakpoints and
others), and a replacement `ge.prx` has to provide them too.

**Next, before milestone 1.** Run the suite on this backend, for an objective list of its gaps. The tests
build from source against the runner (`ge-prx/m0/backend`, with two small SDK functions kept in
`sdk-functions.patch` until they have run). The first run stopped: `signals/pause`, on a stalled list, called its
handler 34,785 times until `printf` crashed, and that crash left the console unable to start apps until a reboot.
The cause is not known. Sample 65 runs the same PAUSE on an unstalled list without trouble.

**Corrections to the design above:**

- The console runs TheOfficialFloW's Adrenaline (installed 2021, flash in `ux0:app/PSPEMUCFW/flash0`,
  `ux0:pspemu/__ADRENALINE__` empty). The `ms0:/__ADRENALINE__/flash0` override read in isage's fork
  does not apply unless we move to that fork or carry the mechanism ourselves.
- Its "Autorun" recovery option is not acted on anywhere in its source: setting it did nothing.
- An XMB plugin calling `sctrlKernelLoadExecVSHMs2` boots an EBOOT with no input. That is the
  test loop now, and the first step towards booting without the XMB at all.
- The driver's `sceGe_driver` NIDs are not those of `libpspge_driver` (see above).
- The bubble's first launch after a reboot only loads the kernel module and exits (read). The
  run script launches twice.

## Open decisions

- **Licence: decided.** GPLv3, the SDK included (2026-11-02). It fits Adrenaline, and PPSSPP
  is GPLv2 or later, so `vitamips_ge_transfer_overlap_row` and any other logic that follows it
  can stay.
- **Upstream or fork.** Isage's fork moves actively. A separate plugin survives that better
  than a patched `adrenaline_user`.

## Not established

Real-game frame time at 960x544 on GXM, which is the largest unknown: our figures are gpSP
and SuperMips, both sprite-heavy, and synthetic list timings. Also ARM decode time, free ARM
cores in this process, how many games GePatch actually runs (its list is an external sheet),
the purpose of `kermit_display`'s two small GE lists, and whether mirrors above `0x04200000`
alias VRAM for the MIPS.
