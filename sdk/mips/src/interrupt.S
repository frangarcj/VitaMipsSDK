  .set noreorder
  .set noat

  .global mips_interrupt_entry
  .ent mips_interrupt_entry
mips_interrupt_entry:
  mfic $k0, $0
  mtic $zero, $0
  addiu $sp, $sp, -128
  sw $at,   0($sp)
  sw $v0,   4($sp)
  sw $v1,   8($sp)
  sw $a0,  12($sp)
  sw $a1,  16($sp)
  sw $a2,  20($sp)
  sw $a3,  24($sp)
  sw $t0,  28($sp)
  sw $t1,  32($sp)
  sw $t2,  36($sp)
  sw $t3,  40($sp)
  sw $t4,  44($sp)
  sw $t5,  48($sp)
  sw $t6,  52($sp)
  sw $t7,  56($sp)
  sw $t8,  60($sp)
  sw $t9,  64($sp)
  sw $ra,  68($sp)
  mfhi $t0
  sw $t0,  72($sp)
  mflo $t0
  sw $t0,  76($sp)
  mfc0 $t0, $14
  sw $t0,  80($sp)
  sw $k0,  84($sp)
  mfc0 $t1, $13
  srl $t2, $t1, 2
  andi $t2, $t2, 0x1f
  bnez $t2, mips_general_exception
  nop
  jal mips_interrupt_dispatch
  nop
  lw $t0,  80($sp)
  mtc0 $t0, $14
  lw $t0,  72($sp)
  mthi $t0
  lw $t0,  76($sp)
  mtlo $t0
  lw $at,   0($sp)
  lw $v0,   4($sp)
  lw $v1,   8($sp)
  lw $a0,  12($sp)
  lw $a1,  16($sp)
  lw $a2,  20($sp)
  lw $a3,  24($sp)
  lw $t0,  28($sp)
  lw $t1,  32($sp)
  lw $t2,  36($sp)
  lw $t3,  40($sp)
  lw $t4,  44($sp)
  lw $t5,  48($sp)
  lw $t6,  52($sp)
  lw $t7,  56($sp)
  lw $t8,  60($sp)
  lw $t9,  64($sp)
  lw $ra,  68($sp)
  lw $k0,  84($sp)
  addiu $sp, $sp, 128
  sync
  mtic $k0, $0
  nop
  nop
  eret
  nop

mips_general_exception:
  # Fault forensics for the C dispatcher: interrupted $ra and $sp.
  lw $t3, 68($sp)
  lui $t4, %hi(vitamips_exception_ra)
  sw $t3, %lo(vitamips_exception_ra)($t4)
  addiu $t3, $sp, 128
  lui $t4, %hi(vitamips_exception_sp)
  sw $t3, %lo(vitamips_exception_sp)($t4)
  lui $t4, %hi(vitamips_exception_frame)
  sw $sp, %lo(vitamips_exception_frame)($t4)
  move $a0, $t1
  move $a1, $t0
  mfc0 $a2, $8
  mfc0 $a3, $12
  jal mips_exception_dispatch
  nop
  beqz $v0, 1f
  nop
  sw $v0, 80($sp)
  b mips_exception_restore
  nop
1:
  mtic $zero, $0
  sync
  # Allegrex halt. Any wakeup returns to the disabled fatal loop.
  .word 0x70000000
  b 1b
  nop

mips_exception_restore:
  lw $t0,  80($sp)
  mtc0 $t0, $14
  lw $t0,  72($sp)
  mthi $t0
  lw $t0,  76($sp)
  mtlo $t0
  lw $at,   0($sp)
  lw $v0,   4($sp)
  lw $v1,   8($sp)
  lw $a0,  12($sp)
  lw $a1,  16($sp)
  lw $a2,  20($sp)
  lw $a3,  24($sp)
  lw $t0,  28($sp)
  lw $t1,  32($sp)
  lw $t2,  36($sp)
  lw $t3,  40($sp)
  lw $t4,  44($sp)
  lw $t5,  48($sp)
  lw $t6,  52($sp)
  lw $t7,  56($sp)
  lw $t8,  60($sp)
  lw $t9,  64($sp)
  lw $ra,  68($sp)
  lw $k0,  84($sp)
  addiu $sp, $sp, 128
  sync
  mtic $k0, $0
  nop
  nop
  eret
  nop
  .end mips_interrupt_entry

  # One-instruction guarded read used only by the transactional memory probe.
  # The exception dispatcher restores the protection word and resumes at the
  # exported fault label, which returns -1 to the unchanged C call frame.
  .global vitamips_guarded_load_u32
  .global vitamips_guarded_load_fault
  .ent vitamips_guarded_load_u32
vitamips_guarded_load_u32:
  lw $v0, 0($a0)
  nop
  sw $v0, 0($a1)
  jr $ra
  move $v0, $zero
vitamips_guarded_load_fault:
  jr $ra
  addiu $v0, $zero, -1
  .end vitamips_guarded_load_u32

  # Guarded single store and guarded call used by the user-RAM range probe.
  # Same dispatcher contract as the guarded load: on any exception while the
  # probe guard is active, execution resumes at the exported fault label with
  # the caller's frame intact.
  .global vitamips_guarded_store_u32
  .global vitamips_guarded_store_fault
  .ent vitamips_guarded_store_u32
vitamips_guarded_store_u32:
  sw $a1, 0($a0)
  nop
  jr $ra
  move $v0, $zero
vitamips_guarded_store_fault:
  jr $ra
  addiu $v0, $zero, -1
  .end vitamips_guarded_store_u32

  .global vitamips_guarded_call_u32
  .global vitamips_guarded_call_fault
  .ent vitamips_guarded_call_u32
vitamips_guarded_call_u32:
  addiu $sp, $sp, -16
  sw $ra, 0($sp)
  sw $a1, 4($sp)
  jalr $a0
  nop
  lw $a1, 4($sp)
  sw $v0, 0($a1)
  lw $ra, 0($sp)
  addiu $sp, $sp, 16
  jr $ra
  move $v0, $zero
vitamips_guarded_call_fault:
  lw $ra, 0($sp)
  addiu $sp, $sp, 16
  jr $ra
  addiu $v0, $zero, -1
  .end vitamips_guarded_call_u32
