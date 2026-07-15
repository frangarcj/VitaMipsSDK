# Sony Kermit Media Engine contract

VitaMips treats Kermit ME as a Sony-owned RPC envelope, not as a generic
command slot. The MIPS producer is `kermit_me_wrapper.elf`; the Vita receiver
worker begins at `pspemu_eboot.elf:0x8100E210` and consumes mode 6 on physical
response channel 2.

## Outer commands

| Command | MIPS arguments | Vita receiver |
|---:|---:|---|
| `0xC5E` | 0 | boots/initializes the Vita-side ME implementation |
| `0xC5F` | 4 | calls the short four-word dispatcher |
| `0xC60` | 9 | dispatches the long ME operation family |

These are outer Kermit commands. The ME operation number is the low 32-bit
word of `args[0]`; for example, an internal operation such as 389 is not a
Kermit command. The producer clears its 0x80-byte request and stores one
32-bit word into the low half of each eight-byte argument slot. Correspondingly
the ARM receiver loads only offsets `0x10`, `0x18`, ... and ignores each high
word.

## Receiver evidence

At `0x8100E26C` the worker waits using the mode supplied in its thread
argument (mode 6 in the process composition). Its dispatch is:

- `0xC5E` calls `0x8101E650`, discards its return and returns zero;
- `0xC5F` loads four low words and calls `0x81010DA4`;
- `0xC60` loads nine low words, returns the sign-extended value `0x80000003`
  for an internal operation greater than 399, and otherwise uses a 400-entry
  halfword branch table beginning at `0x8100E2C4`.

That large table is decisive: the real ME service is the implementation behind
the outer transport, not the old VitaMips graphics experiment that borrowed
`0xC60`. Reusing the shape proves transport only; it does not implement ME.

## VitaMips boundary

The portable ARM service currently reproduces the three outer envelopes,
their low-word ABI and the long-dispatch bound. Actual operations are injected
through explicit boot/short/long callbacks, so unsupported operations fail
instead of being mistaken for a working Media Engine.

Fidelity work proceeds operation by operation from both ends:

1. map the public `sceMeCore` caller to its internal operation and buffer
   directions in `kermit_me_wrapper`;
2. reverse the matching ARM branch-table target and its imports;
3. implement that operation with the same ownership and return semantics;
4. add an offline vector plus a hardware sample that needs the operation.

No ME route is registered by the runner until a real operation backend exists.
This also keeps channel 2 available without advertising false compatibility.
