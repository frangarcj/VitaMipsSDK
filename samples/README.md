# Samples

`triangle/mips/main.c` is the extracted MIPS half of the current hardware
regression. The ARM half temporarily remains the mature `../../VitaMips`
launcher while its SceCompat lifecycle is separated from the GXM service.

The first source-conformance target will be `01-hello-libc`, based on PSPSDK's
`libcglue/light_elf` sample.
