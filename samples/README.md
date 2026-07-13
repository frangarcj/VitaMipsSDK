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

`04-pspsdk-template` is the original PSPSDK `template/elf_template/main.c`.
It uses the real PSPSDK headers unchanged and links its debug symbols from
`libvitamips_pspcompat.a`; hardware produced `[MIPS] Hello World`.

`05-controller` is the first callback-free variant of the PSPSDK controller
sample. ARM publishes through `sceCompatWriteSharedCtrl`; MIPS reads Sony's
shared-SRAM mailbox and commit word without a synchronous RPC. On hardware the
earlier transport completed 180 reads with `requests=0`, `bad=0`; the same
regression is retained for the SceCompat-backed implementation.

`06-display-vblank` initializes the PSPSDK debug framebuffer, waits for three
real Vita display VBlank pulses through the MIPS `sceDisplay` compatibility
layer, and prints the observed counter delta both on screen and to the ARM log.
