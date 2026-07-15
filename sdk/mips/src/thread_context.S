  .set noreorder

  .text
  .global vitamips_thread_context_switch
  .ent vitamips_thread_context_switch
vitamips_thread_context_switch:
  sw    $s0, 0($a0)
  sw    $s1, 4($a0)
  sw    $s2, 8($a0)
  sw    $s3, 12($a0)
  sw    $s4, 16($a0)
  sw    $s5, 20($a0)
  sw    $s6, 24($a0)
  sw    $s7, 28($a0)
  sw    $fp, 32($a0)
  sw    $sp, 36($a0)
  sw    $gp, 40($a0)
  sw    $ra, 44($a0)
  swc1  $f20, 48($a0)
  swc1  $f21, 52($a0)
  swc1  $f22, 56($a0)
  swc1  $f23, 60($a0)
  swc1  $f24, 64($a0)
  swc1  $f25, 68($a0)
  swc1  $f26, 72($a0)
  swc1  $f27, 76($a0)
  swc1  $f28, 80($a0)
  swc1  $f29, 84($a0)
  swc1  $f30, 88($a0)
  swc1  $f31, 92($a0)
  cfc1  $t0, $31
  sw    $t0, 96($a0)

  lw    $s0, 0($a1)
  lw    $s1, 4($a1)
  lw    $s2, 8($a1)
  lw    $s3, 12($a1)
  lw    $s4, 16($a1)
  lw    $s5, 20($a1)
  lw    $s6, 24($a1)
  lw    $s7, 28($a1)
  lw    $fp, 32($a1)
  lw    $sp, 36($a1)
  lw    $gp, 40($a1)
  lw    $ra, 44($a1)
  lwc1  $f20, 48($a1)
  lwc1  $f21, 52($a1)
  lwc1  $f22, 56($a1)
  lwc1  $f23, 60($a1)
  lwc1  $f24, 64($a1)
  lwc1  $f25, 68($a1)
  lwc1  $f26, 72($a1)
  lwc1  $f27, 76($a1)
  lwc1  $f28, 80($a1)
  lwc1  $f29, 84($a1)
  lwc1  $f30, 88($a1)
  lwc1  $f31, 92($a1)
  lw    $t0, 96($a1)
  ctc1  $t0, $31
  jr    $ra
  nop
  .end vitamips_thread_context_switch
