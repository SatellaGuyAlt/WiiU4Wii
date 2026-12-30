# Data-storage exceptions. Faults in the paged window are turned into a call of
# vm_fault() on the faulting thread, with interrupts as they were, so that it
# may sleep on disk I/O; everything else goes to the crash handler.
    .text
    .globl vm_dsi, vm_isi
    .balign 32
vm_isi:                         # code is paged too: the same, with the address of the instruction
    lis     12, __ppc_excpt_buf@ha
    lwz     11, __ppc_excpt_buf@l(12)
    srwi    12, 11, 30
    cmpwi   12, 1
    bne     1f
    mtspr   19, 11
    lis     12, 0x4000          # "not in the page table"
    mtspr   18, 12
    b       vm_dsi
1:  li      11, 4
    b       default
    .balign 32
vm_dsi:                         # r11/r12/CR are saved, translation is on
    mfspr   11, 19              # DAR
    srwi    12, 11, 30
    cmpwi   12, 1
    bne     other
    stwu    1, -240(1)          # stacks are never paged out
    stw     0, 8(1)
    stmw    2, 16(1)            # r2-r31; r11 and r12 are put right below
    mfsprg0 5
    mfsprg1 6
    stw     5, 52(1)
    stw     6, 56(1)
    lis     7, __ppc_excpt_buf@ha
    addi    7, 7, __ppc_excpt_buf@l
    lwz     8, 0(7)             # PC
    lwz     9, 4(7)             # MSR
    clrlwi  9, 9, 16            # without the reasons an instruction fault leaves there
    lwz     10, 8(7)            # CR
    stw     8, 136(1)
    stw     9, 140(1)
    stw     10, 144(1)
    mflr    5
    mfctr   6
    mfxer   7
    stw     5, 148(1)
    stw     6, 152(1)
    stw     7, 156(1)
    mr      3, 11
    mfspr   4, 18               # DSISR
    mr      5, 8
    lis     8, 1f@ha
    addi    8, 8, 1f@l
    rlwinm  9, 9, 0, 19, 17     # no FPU for the fault code
    mtsrr0  8
    mtsrr1  9
    rfi
1:  bl      vm_fault
    mfmsr   3
    rlwinm  3, 3, 0, 17, 15     # interrupts off
    mtmsr   3
    lwz     5, 148(1)
    lwz     6, 152(1)
    lwz     7, 156(1)
    lwz     10, 144(1)
    mtlr    5
    mtctr   6
    mtxer   7
    mtcr    10
    lwz     0, 8(1)
    lmw     13, 60(1)
    lwz     2, 16(1)
    lwz     3, 20(1)
    lwz     4, 24(1)
    lwz     5, 28(1)
    lwz     6, 32(1)
    lwz     7, 36(1)
    lwz     8, 40(1)
    lwz     9, 44(1)
    lwz     10, 48(1)
    lwz     11, 136(1)
    lwz     12, 140(1)
    mfmsr   3
    rlwinm  3, 3, 0, 31, 29
    mtmsr   3
    isync
    mtsrr0  11
    rlwinm  12, 12, 0, 19, 17   # FPU off: another thread may own it by now, it reloads on use
    mtsrr1  12
    lwz     3, 20(1)
    lwz     11, 52(1)
    lwz     12, 56(1)
    addi    1, 1, 240
    rfi
other:
    li      11, 3
default:
    lis     12, __ppc_excpt_buf@ha
    lwz     12, __ppc_excpt_buf@l+4(12)
    andi.   12, 12, 2           # what the default handler expects in CR0
    b       PPCExcptDefaultHandler
