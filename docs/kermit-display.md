# `kermit_display` contract and VitaMips model

This document records the server-side reverse of
`pcff_elf/kd/kermit_display.elf`. It is the reference for the VitaMips display
compatibility layer; client observations alone are not treated as ABI proof.

## Public surface

The PRX exports 23 user functions from `sceDisplay`: mode and framebuffer
set/get, hold/resume, brightness, foreground, frame rate, VCount, current and
accumulated HCount, HCount adjustment, VBlank state/rest, VSync state, and the
single/multi VBlank waits with and without callbacks. The PSPSDK public subset
implemented by VitaMips is:

- `sceDisplaySetMode` / `sceDisplayGetMode`;
- `sceDisplaySetFrameBuf` / `sceDisplayGetFrameBuf`;
- `sceDisplayGetVcount`, current/accumulated HCount and HCount adjustment;
- `sceDisplayIsVblank`, `sceDisplayGetVblankRest`, `sceDisplayIsVsync`;
- all single waits and the two multi-wait symbols;
- foreground state and frame rate.

Brightness, hold and resume policy are not implemented yet. Callback variants
currently preserve the blocking condition but cannot dispatch callbacks until
there is a MIPS callback/scheduler facility.

The recovered user export table is:

| NID | Symbol | NID | Symbol |
|---|---|---|---|
| `0E20F177` | `sceDisplaySetMode` | `21038913` | `sceDisplayIsVsync` |
| `210EAB3A` | `sceDisplayGetAccumulatedHcount` | `289D82FE` | `sceDisplaySetFrameBuf` |
| `31C4BAA8` | `sceDisplayGetBrightness` | `36CDFADE` | `sceDisplayWaitVblank` |
| `40F1469C` | `sceDisplayWaitVblankStartMulti` | `46F186C3` | `sceDisplayWaitVblankStartCB` |
| `4D4E10EC` | `sceDisplayIsVblank` | `69B53541` | `sceDisplayGetVblankRest` |
| `773DD3A3` | `sceDisplayGetCurrentHcount` | `77ED8B3A` | `sceDisplayWaitVblankStartMultiCB` |
| `7ED59BC4` | `sceDisplaySetHoldMode` | `8EB9EC49` | `sceDisplayWaitVblankCB` |
| `984C27E7` | `sceDisplayWaitVblankStart` | `9C6EAAD7` | `sceDisplayGetVcount` |
| `A544C486` | `sceDisplaySetResumeMode` | `A83EF139` | `sceDisplayAdjustAccumulatedHcount` |
| `B4F378FA` | `sceDisplayIsForeground` | `BF79F646` | `sceDisplayGetResumeMode` |
| `DBA6C4C4` | `sceDisplayGetFramePerSec` | `DEA197D4` | `sceDisplayGetMode` |
| `EEDA2E54` | `sceDisplayGetFrameBuf` | | |

## State machine recovered from the PRX

`sceDisplaySetFrameBuf` forwards to an internal routine with display index 2.
The internal display records contain an active and a pending framebuffer.
Immediate/NEXTHSYNC replaces the active record; NEXTVSYNC records a pending
configuration which the display interrupt commits at the next VBlank.
`sceDisplayGetFrameBuf` selects the current or next record according to its
`sync` argument.

The server validates a display index below 4, sync below 2, 16-byte framebuffer
alignment, a non-zero stride divisible by 64, and pixel format 0..3. VitaMips
also restricts the complete surface to the mapped 8 MiB CDRAM aperture before
publishing it to ARM.

Sony derives timing from display registers at `0xBE740004/8`. A frame contains
286 HCount lines and VBlank occupies lines 0..13. Consequently
`sceDisplayIsVblank` is true while current HCount is below 14, and
`sceDisplayGetVblankRest` returns `14-hcount` in that interval and `-1`
otherwise. The nominal LCD rate is 59.94005995 Hz.

The original wait implementation uses a ThreadMan event flag plus KTLS state
for nested waits. VitaMips has no MIPS scheduler yet, so it reproduces the
observable wait conditions with busy loops over an atomic ARM publication of
`{VCount, VBlank timestamp}`. It does not pretend to reproduce ThreadMan
scheduling or callback dispatch.

## VitaMips presentation boundary

MIPS owns PSP display state and framebuffer contents. ARM owns Vita VBlank and
the final `sceDisplaySetFrameBuf`. A seqlock at `0xA8101000` publishes both the
pending activation VCount and VBlank timing, preventing torn 64-bit timestamps.

The standard `sceDisplay` contract remains LCD 480x272. VitaMips adds an
explicit `vitamipsDisplaySetFrameBuf` extension accepting either 480x272 or
native Vita 960x544. The native surface avoids the presenter's 2x software
scaling and is copied 1:1 into its Vita scanout framebuffer. It is not a claim
that Sony's PSP API accepts Vita dimensions, nor is it a zero-copy GXM path.

The literal PRX also coordinates LCDC, DMA and GE hardware. Those private
driver operations cannot be reused safely in the current bare-metal setup;
VitaMips models their public state and timing effects at the ARM boundary.

## Hardware evidence

On 2026-07-13, `06-display-vblank` observed exactly three real pulses
(`163 -> 166`) and exited at stage 256 with no bad requests. The native sample
accepted a 960x544 RGBA framebuffer (`result=0`, VCount 169) with the same clean
shutdown. Restart testing also exposed that CDRAM retained the previous timing
snapshot; runtime startup now invalidates its seqlock generation before the
first ARM publication, and the PSP VBlank regression passes after that fix.
