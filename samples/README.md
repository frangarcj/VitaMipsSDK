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
