  .set noreorder
  .text
  .align 2

  .global vitamips_mmu_read_config1
  .ent vitamips_mmu_read_config1
vitamips_mmu_read_config1:
  # mfc0 $v0, $16, 1. The PSP binutils assembler rejects the select operand.
  .word 0x40028001
  jr $ra
  nop
  .end vitamips_mmu_read_config1
