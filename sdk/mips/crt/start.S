  .set noreorder

  .section .text.start, "ax", @progbits
  .global _start
  .ent _start
_start:
  mfc0  $k0, $12
  lui   $k1, 0xffbf
  ori   $k1, $k1, 0xfff9
  and   $k0, $k0, $k1
  move  $k1, $0
  mtc0  $k0, $12
  la    $gp, _gp
  lui   $sp, 0x8880
  addiu $sp, $sp, -64
  la    $v0, _vitamips_crt_start
  jr    $v0
  nop

1:
  break
  b     1b
  nop
  .end _start
