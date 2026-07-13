# Newlib boundary — decision gate before phase 3

Status: discussion required; phase 3 must not start until this boundary is
agreed.

There are two independent C runtimes in one product:

- ARM runner: VitaSDK's ARM Newlib and Vita kernel syscalls.
- MIPS payload: PSPDEV's MIPS Newlib linked into a bare-metal image, with
  VitaMips syscall glue and no PSP kernel.

They do not share allocator state, `FILE`, `errno`, locale, locks or pointers.
An ARM Newlib function cannot be called from MIPS across Kermit. Services carry
plain versioned wire data and offsets into CDRAM; each side performs its own
libc operation locally.

Questions to settle before PSPSDK compatibility:

1. Whether PSPDEV Newlib is the permanent MIPS libc or only the bootstrap libc.
2. Which operations remain local MIPS code and which become ARM services.
3. Whether stdio paths (`fopen`, `fread`) proxy through the same ARM filesystem
   service as `sceIo*`, while formatting and buffering remain MIPS-local.
4. Whether MIPS Newlib stays single-threaded or gains per-thread reentrancy when
   a scheduler appears.
5. Which ABI/version of PSPDEV headers and Newlib the SDK supports.
6. How cancellation, blocking and `errno` are translated across service calls.

Current safe rule: pure computation, formatting and heap allocation stay on
MIPS; ownership of Vita resources and kernel objects stays on ARM. No structure
owned by either Newlib crosses the wire.
