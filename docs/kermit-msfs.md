# Sony MSFS contract

VitaMips uses two 64-byte-aligned `0x4000` bounce buffers in payload BSS through
their uncached KSEG1 aliases. Paths and write data are copied into them before
the mode-3 request; read data is copied back after the response. The second
buffer carries two-path operations, stat objects and directory entries. This avoids
invalidating partial cache lines belonging to the active MIPS stack. Public
reads and writes larger than one Sony-sized chunk are split into repeated
requests by the MIPS client.

The producer reverse confirms that this loop belongs on MIPS. The `C5E` read
path in Sony's text repeatedly submits mode-3 requests, advances the caller
buffer and accumulates the result until a short read, EOF or error. It also
splits the leading unaligned cache-line fragment from the aligned body. The
VitaMips bounce buffer removes that cache-line hazard while preserving the
repeated-request semantics for public transfers larger than `0x4000`.

The filesystem boundary is not a VitaMips-specific RPC. Sony's
`kermit_msfs.elf` registers the PSP `ms0:` device and sends its operations over
Kermit mode 3/channel 0. `kermit_flashfs.elf` uses the same operation worker on
mode 4 for flash devices.

Primary evidence comes from both endpoints:

- MIPS producers `pcff_elf/kd/kermit_msfs.elf` and
  `pcff_elf/kd/kermit_flashfs.elf`;
- the mode 3/4 worker at `pspemu_eboot.elf:0x810081a0`;
- Vita imports for `sceIoOpen/Close/Read/Write/Lseek`, directory and metadata
  operations.

## Command map

The ARM worker subtracts `0xC5D` and branches through a 19-entry table. Its
function-table offsets and argument shapes correlate the commands exactly:

| Command | Operation | Request arguments |
|---:|---|---|
| `C5D` | chstat | path buffer, stat buffer, bits |
| `C5E` | read | handle, output buffer, size |
| `C5F` | dopen | path buffer |
| `C60` | devctl | device, command, input buffer/size, output buffer/size |
| `C61` | rmdir | path buffer |
| `C62` | lseek | handle, signed 64-bit offset, whence |
| `C63` | device init | device argument |
| `C64` | dclose | directory handle |
| `C65` | dread | directory handle, 0x160-byte output |
| `C66` | mkdir | path buffer, mode |
| `C67` | open | path buffer, flags, mode |
| `C68` | rename | old path buffer, new path buffer |
| `C69` | getstat | path buffer, 0x58-byte output |
| `C6A` | write | handle, input buffer, size |
| `C6B` | close | handle |
| `C6C` | remove | path buffer |
| `C6D` | chdir | path buffer |
| `C6E` | device exit | device argument |
| `C6F` | ioctl | handle, command, input buffer/size, output buffer/size |

Arguments occupy the low word of successive 64-bit Kermit argument slots,
except the signed seek offset, which occupies its complete slot. The producer
uses `sceKermitMemorySetArgument` for every pointer: CDRAM buffers are published
as PSP physical addresses and tagged input/output for cache ownership. Sony's
ARM worker caps ordinary mapped path/data buffers at `0x4000`, stat at `0x58`
and directory entries at `0x160`.

## VitaMips policy

VitaMips reproduces mode 3 and these command numbers. `sceIo*` compatibility
and Newlib hooks call one MIPS client, while one ARM provider translates
`ms0:/` beneath a configured Vita root. The default `CONFINED` policy rejects
absolute Vita paths, extra device prefixes, backslashes and `..` components.

An explicit ARM-owned `TRUSTED_NATIVE` policy additionally accepts native Vita
paths such as `ux0:data/roms/game.bin`. It still rejects traversal and malformed
device paths, and `ms0:` remains mapped below its configured root. This bypasses
only VitaMips' logical filesystem root; it does not bypass Vita kernel or mount
permissions. The sample runner enables it only when built with
`VITAMIPS_MSFS_TRUSTED=1` and prints a warning at startup.

The compatibility library exports the PSPSDK-declared `sceIoOpen`,
`sceIoClose`, `sceIoRead`, `sceIoWrite`, `sceIoLseek`, `sceIoMkdir`,
`sceIoRmdir`, `sceIoRename`, `sceIoRemove`, `sceIoGetstat`, `sceIoDopen`,
`sceIoDread`, `sceIoDclose`, `sceIoChstat` and `sceIoChdir` symbols as a thin
surface over that same client. Newlib and `sceIo*` therefore share handles and
wire semantics rather than maintaining separate filesystem stacks.

`C69` publishes an explicit `0x58` stat wire object. The fields match the
observed PSP/Vita layout, but both endpoints copy them explicitly instead of
sharing native structs. `C65` similarly publishes a `0x160` directory entry;
the ARM-only `d_private` pointer is replaced with zero before MIPS sees it.
File and directory handles carry distinct backend types so `Close` and
`Dclose` cannot be interchanged accidentally.

The current directory is MIPS-client state, initially `ms0:/`. `C6D` resolves
the requested path, asks ARM to validate that the target is a directory, and
only then commits the new MIPS cwd. Vita's public user API does not export a
process `sceIoChdir`, so ARM performs the equivalent validation with
`sceIoDopen/sceIoDclose`; subsequent relative paths are made device-qualified
on MIPS before crossing Kermit. `C5D` copies the complete `0x58` input stat and
passes Sony's change-bit mask unchanged to Vita `sceIoChstat`.

Handles remain opaque across the boundary. The ARM provider owns a bounded
handle table rather than exposing arbitrary Vita descriptors. Synchronous I/O
comes first; Sony's PSP `IoFileMgr` supplies its own asynchronous/threading
layer, which VitaMips cannot reproduce until a MIPS scheduler exists.

This design deliberately does not reuse mode 15 for files. It preserves Sony's
service split and lets future PSP-compatible code use the same command ABI.

`devctl C60` and `ioctl C6F` remain deliberately unexported. Their transport
shapes are recovered, but their command numbers define additional per-device
contracts and authority; blindly forwarding arbitrary buffers or translating
`ms0:` to a Vita device would make the trusted boundary broader than the API
claims. Each useful command must be recovered and admitted explicitly. `C63`
and `C6E` are device lifecycle hooks and belong to service start/stop rather
than application-facing file calls.
