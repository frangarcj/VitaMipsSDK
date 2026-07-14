# Bare-metal libc contract

VitaMipsSDK links PSPDEV's Newlib directly with `-nostdlib`. It does not link
PSPSDK `libcglue`, pthreads, PSP kernel libraries or import stubs.

## Memory

- The linker places a 16-byte-aligned local heap between `__heap_start` and
  `__heap_end`.
- `__heap_end` leaves a fixed 128 KiB stack guard below `0x88800000`.
- `_sbrk` rejects overflow, exhaustion and shrink below the heap start.
- Newlib supplies `malloc`, `calloc`, `realloc` and `free` over that boundary.
- `VitaMipsCdramAllocator` is a separate resettable linear allocator for
  shared-buffer offsets. It never returns raw ARM or MIPS pointers.

## Time

CP0 Count does not advance in the current Vita compatibility environment.
ARM therefore publishes two 64-bit clocks through seqlock snapshots:

- `sceKernelGetSystemTimeWide()` for `CLOCK_MONOTONIC`;
- Vita `SceRtc` converted to Unix microseconds for `CLOCK_REALTIME` and
  `_gettimeofday`.

## Concurrency

The current MIPS runtime is single-threaded and its Newlib locks are no-ops.
Calling libc, allocation, logging or time functions from an interrupt handler
is unsupported. IRQ handlers may only update bounded primitive state and must
defer libc work to the main loop.

`_open`, `_close`, `_read`, `_write` and `_lseek` use the same mode-3 MSFS
client as the implemented `sceIo*` compatibility layer. Formatting, buffering,
`FILE`, `errno` and heap state stay entirely inside MIPS Newlib; only primitive
path/buffer operations cross Kermit. ARM owns Vita descriptors behind opaque
handles and confines `ms0:` to `ux0:data/VitaMips/ms0`. `fopen/fwrite/fread`
and `fclose` have completed a multichunk hardware round-trip.

Relative paths are resolved by the MIPS MSFS client against a private cwd,
initially `ms0:/`. `sceIoChdir` validates a new directory through Sony command
`C6D` before committing it, so Newlib and the PSPSDK-compatible calls observe
the same current directory without depending on ARM process-global state.

Path-based `stat()` uses the recovered `C69` command and converts its explicit
`0x58` wire structure to Newlib mode and size. `_fstat(fd)` resolves the
canonical path recorded for the opaque MIPS handle and uses the same command;
rename updates that record. The limitation is unlink-while-open: because `C69`
addresses a path, the removed file can no longer be queried like a native open
descriptor.

Syscall glue converts negative host errno values and PSP-style `0x800100xx`
results into Newlib's `-1` plus `errno` convention. Exact timestamps are still
not populated in the reduced stat conversion; mode and size are covered by
offline and hardware regressions. Hardware also verifies that a missing path
returns `-1` with `ENOENT` through the complete MIPS→ARM path.
