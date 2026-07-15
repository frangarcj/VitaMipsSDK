# Sony Kermit audio-out contract

VitaMips audio-out follows Sony's producer and consumer rather than defining a
PCM wire protocol. The MIPS producer is `pcff_elf/kd/kermit_audio.elf`; the ARM
consumer is the mode-5 worker at `pspemu_eboot.elf:0x8100D540`.

## Routing and commands

`kermit_audio` sends mode 5 through physical channel 1. The ARM worker waits on
that route, subtracts `0x3DF` and dispatches six commands:

| Command | Reversed ARM behavior |
|---:|---|
| `0x3DF` | maps 0x100 bytes from `args[0]` and registers the producer control object |
| `0x3E0` | returns the current output-state scalar |
| `0x3E1` | clears output state and runs the stop transition |
| `0x3E2` | sets output state and runs the start transition |
| `0x3E3` | returns the literal value zero in this receiver build |
| `0x3E4` | accepts one final stereo PCM block |

The receiver dispatch was recovered from the `tbb` table at
`pspemu_eboot.elf:0x8100D594`: indices `0..5` map in order to the six commands
above. VitaMips registers the complete family on the same mode/channel. The
deeper producer-control contents and transition timing belong to the MIPS
audio scheduler and must not be replaced by invented wire fields.

## Command `0x3E4`

The MIPS wrapper at `kermit_audio.elf:0x27C0` receives four arguments. It calls
the Kermit memory helper for argument zero with input direction and
`frames * 4` bytes, then sends:

```text
mode    = 5
channel = 1
command = 0x3E4
argc    = 4
args[0] = stereo signed-16 PCM buffer
args[1] = frame count
args[2] = volume
args[3] = sample frequency
```

The meanings are not inferred from names alone. `sceAudioSRCChReserve` stores
its sample count and accepted frequency in the fields later passed as
`args[1]` and `args[3]`; `sceAudioSRCOutputBlocking` supplies the value later
passed as `args[2]`. The supported producer frequencies observed in its switch
include 8,000, 11,025, 12,000, 16,000, 22,050, 24,000, 32,000, 44,100 and
48,000 Hz.

The ARM `0x3E4` case maps exactly `frames * 4` input bytes and records an
internal 24-byte entry containing timestamp, mapped buffer, frame count,
volume and frequency. It advances an eight-entry queue and wakes a separate
audio thread. Sony opens a Vita BGM port with `sceAudioOutOpenPort`, stereo
mode, 44,100 Hz and a 64-frame native block, then feeds it through blocking
`sceAudioOutOutput` calls.

The `0x3E4` response is the result of signalling that audio thread, normally
zero; it is not the return value of `sceAudioOutOutput`. The PSP-facing MIPS
layer converts a non-negative transport result to the logical sample count.

## VitaMips policy

The first implementation keeps the exact mode/command/argument ABI and the
dedicated physical channel. Its callback-free `sceAudioOutputBlocking` lets
the channel-1 worker call the Vita blocking output directly: the sole MIPS
caller must retain its buffer anyway, and no filesystem/display route shares
that physical response channel. This is a scheduling adaptation, not a wire
ABI change.

MIPS application buffers live in the same CDRAM window but may be cached. The
initial client therefore copies into an aligned uncached bounce buffer before
publishing `args[0]`. A later native VitaMips zero-copy API can require an
explicit shared/uncached allocation; ordinary PSPSDK pointers must remain
correct without such knowledge.

The Vita backend opens a BGM port on the first block, reconfigures it if frame
count or frequency changes, applies the PSP volume to both channels and calls
`sceAudioOutOutput`. Shutdown drains and releases that port after stopping the
Kermit worker.

Standard PSP audio exposes eight independently reserved logical channels and
Sony mixes them before the final Kermit stream. The initial direct-output
subset is sufficient for one active channel and must be labelled adapted until
multi-channel mixing is reproduced. `pspaudiolib` callbacks additionally need
a MIPS scheduler or an explicit cooperative pump; they must not run from an
interrupt handler or be hidden inside an unrelated display call.
