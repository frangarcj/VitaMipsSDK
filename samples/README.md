# Samples

`triangle/mips/main.c` is the extracted MIPS half of the current hardware
regression. The ARM half temporarily remains the mature `../../VitaMips`
launcher while its SceCompat lifecycle is separated from the GXM service.

The first source-conformance target will be `01-hello-libc`, based on PSPSDK's
`libcglue/light_elf` sample. It compiles from the PSPSDK-style source with our
CRT and Newlib glue, and its ARM log has been verified on real Vita hardware.

`02-libc-heap` is a purpose-built conformance sample because PSPSDK has no small
standalone allocator sample. It reports individual results for malloc/calloc/
realloc/free, formatting, parsing, errno, monotonic time and Vita RTC time.
