/* Port of pcff sysmem sceSuspendForKernel_67B59042/B2C9640B.
   The 1024-byte image covers callee-saved GPRs, FPU, CP0 and all VFPU state. */

#define COP0_STATE_BAD_VADDR $8
#define COP0_STATE_COUNT $9
#define COP0_STATE_COMPARE $11
#define COP0_STATE_STATUS $12
#define COP0_STATE_CAUSE $13
#define COP0_STATE_EPC $14
#define COP0_STATE_PRID $15
#define COP0_STATE_EBASE $25
#define COP0_STATE_TAG_LO $28
#define COP0_STATE_TAG_HI $29
#define COP0_STATE_ERROR_PC $30
#define VFPU_PFXS $128
#define VFPU_PFXT $129
#define VFPU_PFXD $130
#define VFPU_CC $131
#define VFPU_INF4 $132
#define VFPU_REV $135
#define VFPU_RCX0 $136
#define VFPU_RCX1 $137
#define VFPU_RCX2 $138
#define VFPU_RCX3 $139
#define VFPU_RCX4 $140
#define VFPU_RCX5 $141
#define VFPU_RCX6 $142
#define VFPU_RCX7 $143
#define zr zero

.set noat
.set noreorder

.text

vitamips_power_context_save_to:
    move $t9, $ra
    sw $s0, 0($a0)
    sw $s1, 4($a0)
    sw $s2, 8($a0)
    sw $s3, 12($a0)
    sw $s4, 16($a0)
    sw $s5, 20($a0)
    sw $s6, 24($a0)
    sw $s7, 28($a0)
    sw $k0, 32($a0)
    sw $k1, 36($a0)
    sw $gp, 40($a0)
    sw $sp, 44($a0)
    sw $fp, 48($a0)
    sw $ra, 52($a0)
    mfc0 $v0, COP0_STATE_STATUS
    lui $t1, 0x2000
    or $t1, $v0, $t1
    mtc0 $t1, COP0_STATE_STATUS
    nop
    nop
    cfc1 $t0, $0
    cfc1 $t1, $31
    sw $t0, 56($a0)
    sw $t1, 60($a0)
    swc1 $0, 64($a0)
    swc1 $1, 68($a0)
    swc1 $2, 72($a0)
    swc1 $3, 76($a0)
    swc1 $4, 80($a0)
    swc1 $5, 84($a0)
    swc1 $6, 88($a0)
    swc1 $7, 92($a0)
    swc1 $8, 96($a0)
    swc1 $9, 100($a0)
    swc1 $10, 104($a0)
    swc1 $11, 108($a0)
    swc1 $12, 112($a0)
    swc1 $13, 116($a0)
    swc1 $14, 120($a0)
    swc1 $15, 124($a0)
    swc1 $16, 128($a0)
    swc1 $17, 132($a0)
    swc1 $18, 136($a0)
    swc1 $19, 140($a0)
    swc1 $20, 144($a0)
    swc1 $21, 148($a0)
    swc1 $22, 152($a0)
    swc1 $23, 156($a0)
    swc1 $24, 160($a0)
    swc1 $25, 164($a0)
    swc1 $26, 168($a0)
    swc1 $27, 172($a0)
    swc1 $28, 176($a0)
    swc1 $29, 180($a0)
    swc1 $30, 184($a0)
    swc1 $31, 188($a0)
    mtc0 $v0, COP0_STATE_STATUS
    nop
    nop
    addiu $t8, $a0, 192
    move $t0, $zr
    move $t1, $zr
    move $t2, $zr
    move $t3, $zr
    move $t4, $zr
    move $t5, $zr
    move $t6, $zr
    bal vitamips_power_context_store8
    move $t7, $zr
    mfc0 $t0, COP0_STATE_BAD_VADDR
    mfc0 $t1, COP0_STATE_COUNT
    move $t2, $zr
    mfc0 $t3, COP0_STATE_COMPARE
    mfc0 $t4, COP0_STATE_STATUS
    mfc0 $t5, COP0_STATE_CAUSE
    mfc0 $t6, COP0_STATE_EPC
    bal vitamips_power_context_store8
    mfc0 $t7, COP0_STATE_PRID
    move $t0, $zr
    move $t1, $zr
    move $t2, $zr
    move $t3, $zr
    move $t4, $zr
    mfc0 $t5, $21
    mfc0 $t6, $22
    bal vitamips_power_context_store8
    move $t7, $zr
    mfc0 $t0, $24
    mfc0 $t1, COP0_STATE_EBASE
    move $t2, $zr
    move $t3, $zr
    mfc0 $t5, COP0_STATE_TAG_LO
    mfc0 $t6, COP0_STATE_TAG_HI
    bal vitamips_power_context_store8
    mfc0 $t7, COP0_STATE_ERROR_PC
    cfc0 $t0, $0
    cfc0 $t1, $1
    cfc0 $t2, $2
    cfc0 $t3, $3
    cfc0 $t4, $4
    cfc0 $t5, $5
    cfc0 $t6, $6
    bal vitamips_power_context_store8
    cfc0 $t7, $7
    cfc0 $t0, $8
    cfc0 $t1, $9
    cfc0 $t2, $10
    cfc0 $t3, $11
    cfc0 $t4, $12
    cfc0 $t5, $13
    cfc0 $t6, $14
    bal vitamips_power_context_store8
    cfc0 $t7, $15
    cfc0 $t0, $16
    cfc0 $t1, $17
    cfc0 $t2, $18
    cfc0 $t3, $19
    cfc0 $t4, $20
    cfc0 $t5, $21
    cfc0 $t6, $22
    bal vitamips_power_context_store8
    cfc0 $t7, $23
    cfc0 $t0, $24
    cfc0 $t1, $25
    cfc0 $t2, $26
    cfc0 $t3, $27
    cfc0 $t4, $28
    cfc0 $t5, $29
    cfc0 $t6, $30
    bal vitamips_power_context_store8
    cfc0 $t7, $31
    mfc0 $v0, COP0_STATE_STATUS
    lui $t1, 0x4000
    or $t1, $v0, $t1
    mtc0 $t1, COP0_STATE_STATUS
    nop
    nop
    mfvc $t0, VFPU_PFXS
    mfvc $t1, VFPU_PFXT
    mfvc $t2, VFPU_PFXD
    mfvc $t3, VFPU_CC
    mfvc $t4, VFPU_INF4
    move $t5, $zr
    move $t6, $zr
    bal vitamips_power_context_store8
    mfvc $t7, VFPU_REV
    mfvc $t0, VFPU_RCX0
    mfvc $t1, VFPU_RCX1
    mfvc $t2, VFPU_RCX2
    mfvc $t3, VFPU_RCX3
    mfvc $t4, VFPU_RCX4
    mfvc $t5, VFPU_RCX5
    mfvc $t6, VFPU_RCX6
    bal vitamips_power_context_store8
    mfvc $t7, VFPU_RCX7
    sv.q       C000, 0($t8)
    sv.q       C010, 16($t8)
    sv.q       C020, 32($t8)
    sv.q       C030, 48($t8)
    sv.q       C100, 64($t8)
    sv.q       C110, 80($t8)
    sv.q       C120, 96($t8)
    sv.q       C130, 112($t8)
    sv.q       C200, 128($t8)
    sv.q       C210, 144($t8)
    sv.q       C220, 160($t8)
    sv.q       C230, 176($t8)
    sv.q       C300, 192($t8)
    sv.q       C310, 208($t8)
    sv.q       C320, 224($t8)
    sv.q       C330, 240($t8)
    sv.q       C400, 256($t8)
    sv.q       C410, 272($t8)
    sv.q       C420, 288($t8)
    sv.q       C430, 304($t8)
    sv.q       C500, 320($t8)
    sv.q       C510, 336($t8)
    sv.q       C520, 352($t8)
    sv.q       C530, 368($t8)
    sv.q       C600, 384($t8)
    sv.q       C610, 400($t8)
    sv.q       C620, 416($t8)
    sv.q       C630, 432($t8)
    sv.q       C700, 448($t8)
    sv.q       C710, 464($t8)
    sv.q       C720, 480($t8)
    sv.q       C730, 496($t8)
    mtc0 $v0, COP0_STATE_STATUS
    nop
    nop
    jr $t9
    move $v0, $zr

vitamips_power_context_store8:
    sw $t0, 0($t8)
    sw $t1, 4($t8)
    sw $t2, 8($t8)
    sw $t3, 12($t8)
    sw $t4, 16($t8)
    sw $t5, 20($t8)
    sw $t6, 24($t8)
    sw $t7, 28($t8)
    jr $ra
    addiu $t8, $t8, 32

vitamips_power_context_restore_to:
    move $at, $zr
    move $v0, $zr
    move $v1, $zr
    move $a2, $zr
    move $a3, $zr
    lw $s0, 0($a0)
    lw $s1, 4($a0)
    lw $s2, 8($a0)
    lw $s3, 12($a0)
    lw $s4, 16($a0)
    lw $s5, 20($a0)
    lw $s6, 24($a0)
    lw $s7, 28($a0)
    lw $k0, 32($a0)
    lw $k1, 36($a0)
    lw $gp, 40($a0)
    lw $sp, 44($a0)
    lw $fp, 48($a0)
    lw $t9, 52($a0)
    mfc0 $t0, COP0_STATE_STATUS
    lui $t1, 0x2000
    or $t1, $t0, $t1
    mtc0 $t1, COP0_STATE_STATUS
    nop
    nop
    lw $t0, 60($a0)
    ctc1 $t0, $31
    lwc1 $0, 64($a0)
    lwc1 $1, 68($a0)
    lwc1 $2, 72($a0)
    lwc1 $3, 76($a0)
    lwc1 $4, 80($a0)
    lwc1 $5, 84($a0)
    lwc1 $6, 88($a0)
    lwc1 $7, 92($a0)
    lwc1 $8, 96($a0)
    lwc1 $9, 100($a0)
    lwc1 $10, 104($a0)
    lwc1 $11, 108($a0)
    lwc1 $12, 112($a0)
    lwc1 $13, 116($a0)
    lwc1 $14, 120($a0)
    lwc1 $15, 124($a0)
    lwc1 $16, 128($a0)
    lwc1 $17, 132($a0)
    lwc1 $18, 136($a0)
    lwc1 $19, 140($a0)
    lwc1 $20, 144($a0)
    lwc1 $21, 148($a0)
    lwc1 $22, 152($a0)
    lwc1 $23, 156($a0)
    lwc1 $24, 160($a0)
    lwc1 $25, 164($a0)
    lwc1 $26, 168($a0)
    lwc1 $27, 172($a0)
    lwc1 $28, 176($a0)
    lwc1 $29, 180($a0)
    lwc1 $30, 184($a0)
    lwc1 $31, 188($a0)
    addiu $t8, $a0, 192
    bal vitamips_power_context_load8
    nop
    bal vitamips_power_context_load8
    nop
    mtc0 $t4, COP0_STATE_STATUS
    mtc0 $t5, COP0_STATE_CAUSE
    mtc0 $t6, COP0_STATE_EPC
    bal vitamips_power_context_load8
    nop
    bal vitamips_power_context_load8
    nop
    mtc0 $t1, COP0_STATE_EBASE
    mtc0 $t4, COP0_STATE_TAG_LO
    mtc0 $t5, COP0_STATE_TAG_HI
    mtc0 $t6, COP0_STATE_ERROR_PC
    bal vitamips_power_context_load8
    nop
    ctc0 $t0, $0
    ctc0 $t1, $1
    ctc0 $t2, $2
    ctc0 $t3, $3
    ctc0 $t4, $4
    ctc0 $t5, $5
    ctc0 $t6, $6
    bal vitamips_power_context_load8
    ctc0 $t7, $7
    ctc0 $t0, $8
    ctc0 $t1, $9
    ctc0 $t2, $10
    ctc0 $t3, $11
    ctc0 $t4, $12
    ctc0 $t5, $13
    ctc0 $t6, $14
    bal vitamips_power_context_load8
    ctc0 $t7, $15
    ctc0 $t0, $16
    ctc0 $t1, $17
    ctc0 $t2, $18
    ctc0 $t3, $19
    ctc0 $t4, $20
    ctc0 $t5, $21
    ctc0 $t6, $22
    bal vitamips_power_context_load8
    ctc0 $t7, $23
    ctc0 $t0, $24
    ctc0 $t1, $25
    ctc0 $t2, $26
    ctc0 $t3, $27
    ctc0 $t4, $28
    ctc0 $t5, $29
    ctc0 $t6, $30
    ctc0 $t7, $31
    mfc0 $v0, COP0_STATE_STATUS
    lui $t1, 0x4000
    or $t1, $v0, $t1
    mtc0 $t1, COP0_STATE_STATUS
    nop
    nop
    bal vitamips_power_context_load8
    nop
    mtvc $t0, VFPU_PFXS
    mtvc $t1, VFPU_PFXT
    mtvc $t2, VFPU_PFXD
    mtvc $t3, VFPU_CC
    bal vitamips_power_context_load8
    mtvc $t4, VFPU_INF4
    mtvc $t0, VFPU_RCX0
    mtvc $t1, VFPU_RCX1
    mtvc $t2, VFPU_RCX2
    mtvc $t3, VFPU_RCX3
    mtvc $t4, VFPU_RCX4
    mtvc $t5, VFPU_RCX5
    mtvc $t6, VFPU_RCX6
    mtvc $t7, VFPU_RCX7
    lv.q       C000, 0($t8)
    lv.q       C010, 16($t8)
    lv.q       C020, 32($t8)
    lv.q       C030, 48($t8)
    lv.q       C100, 64($t8)
    lv.q       C110, 80($t8)
    lv.q       C120, 96($t8)
    lv.q       C130, 112($t8)
    lv.q       C200, 128($t8)
    lv.q       C210, 144($t8)
    lv.q       C220, 160($t8)
    lv.q       C230, 176($t8)
    lv.q       C300, 192($t8)
    lv.q       C310, 208($t8)
    lv.q       C320, 224($t8)
    lv.q       C330, 240($t8)
    lv.q       C400, 256($t8)
    lv.q       C410, 272($t8)
    lv.q       C420, 288($t8)
    lv.q       C430, 304($t8)
    lv.q       C500, 320($t8)
    lv.q       C510, 336($t8)
    lv.q       C520, 352($t8)
    lv.q       C530, 368($t8)
    lv.q       C600, 384($t8)
    lv.q       C610, 400($t8)
    lv.q       C620, 416($t8)
    lv.q       C630, 432($t8)
    lv.q       C700, 448($t8)
    lv.q       C710, 464($t8)
    lv.q       C720, 480($t8)
    lv.q       C730, 496($t8)
    mtc0 $v0, COP0_STATE_STATUS
    nop
    nop
    move $ra, $t9
    move $t0, $zr
    move $t1, $zr
    move $t2, $zr
    move $t3, $zr
    move $t4, $zr
    move $t5, $zr
    move $t6, $zr
    move $t7, $zr
    move $t8, $zr
    move $t9, $zr
    jr $ra
    move $v0, $a1

vitamips_power_context_load8:
    lw $t0, 0($t8)
    lw $t1, 4($t8)
    lw $t2, 8($t8)
    lw $t3, 12($t8)
    lw $t4, 16($t8)
    lw $t5, 20($t8)
    lw $t6, 24($t8)
    lw $t7, 28($t8)
    jr $ra
    addiu $t8, $t8, 32

    .globl vitamips_power_context_save
vitamips_power_context_save:
    lui $a0, %hi(vitamips_power_context)
    addiu $a0, $a0, %lo(vitamips_power_context)
    j vitamips_power_context_save_to
    nop

    .globl vitamips_power_context_restore
vitamips_power_context_restore:
    move $a1, $a0
    lui $a0, %hi(vitamips_power_context)
    addiu $a0, $a0, %lo(vitamips_power_context)
    j vitamips_power_context_restore_to
    nop

.globl vitamips_power_resume_entry
.ent vitamips_power_resume_entry
vitamips_power_resume_entry:
    jal vitamips_power_cold_resume
    nop
    addiu $a0, $zero, 1
    j vitamips_power_context_restore
    nop
.end vitamips_power_resume_entry

.section .bss
.align 6
.globl vitamips_power_context
.type vitamips_power_context, @object
vitamips_power_context:
    .space 1024
.size vitamips_power_context, 1024
