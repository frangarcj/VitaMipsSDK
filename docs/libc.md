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

Unsupported file syscalls return `-1` with explicit `errno`; stdout and stderr
are the only implemented descriptors until the filesystem service lands.
