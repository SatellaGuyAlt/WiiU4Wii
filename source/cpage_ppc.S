# CPAGE 3 for Broadway, see cpage.h for the format and cpage.c for the same in C.
    .text
# ---- uint32_t cpage_pack(const void *page, void *dst, uint32_t limit, uint16_t *hash) ----
# r3 page   r4 dst   r5 dst+limit   r6 hash   r7 output   r8 place of the open flag word
# r17 scratch   r18 distance of the last match
# r9 flags, a 1 above the tags so far   r10 word before   r11 this word   r12 offset in the page
# r19 scratch   r20 its high half   r21 page+4   r22 next word   r23 0x10000000   r24 its hash   r25 next line to prefetch
# r26 dst+slack   r27 0x01000000   r28 hash factor   r30 place in the hash table   r31 tag
# The next word is loaded and hashed while this one is sorted. That reads up to 8 bytes behind the page.
    .globl cpage_pack
    .type cpage_pack, @function
    .balign 32
cpage_pack:
    stwu    1, -80(1)
    stmw    17, 16(1)
    add     5, 4, 5
    mr      8, 4
    addi    7, 4, 4
    li      9, 1
    li      10, 0
    li      20, 0
    li      18, 4
    li      12, 0
    addi    21, 3, 4
    addi    26, 4, 60
    lis     27, 0x0100
    lis     28, 0x9E37
    ori     28, 28, 0x79B1
    lis     23, 0x1000
    li      25, 32
    dcbt    3, 25
    li      25, 64
    dcbt    3, 25
    li      25, 96
    li      0, 64               # an empty table: a stale entry would fetch some far part of the page
    mr      29, 6
    mtctr   0
1:  dcbz    0, 29
    addi    29, 29, 32
    bdnz    1b
    lwz     11, 0(3)
    mullw   30, 11, 28
    rlwinm  30, 30, 11, 21, 30
    b       word
    .balign 32
word:
    lhzx    31, 6, 30
    addis   29, 11, 0x0080
    lwzx    22, 21, 12
    subf    19, 20, 11
    sthx    12, 6, 30
    cmplw   1, 29, 27           # cr1 lt: high half is a small number
    lwzx    30, 3, 31
    addis   29, 19, 0x0080
    addi    0, 11, 0x0080
    mullw   24, 22, 28
    cmplw   5, 29, 27           # cr5 lt: high half is near the one before
    rlwinm  0, 0, 0, 16, 23
    subf    29, 10, 11
    cmpwi   6, 0, 0             # cr6 eq: low half is a small number
    addi    0, 29, 0x0080
    cmplw   0, 30, 11
    rlwinm  0, 0, 0, 16, 23
    cmpwi   7, 0, 0             # cr7 eq: low half is near the one before
    beq-    0, repeat
plain:
    blt-    1, hi_small
    blt-    5, hi_near
    beq-    6, lo_small
    beq-    7, lo_near
    stw     11, 0(7)            # RR
    addi    7, 7, 4
    li      31, 0
next:                           # this word is done
    clrrwi  20, 11, 16
    addi    12, 12, 4
    mr      10, 11
    rlwinm  30, 24, 11, 21, 30
    mr      11, 22
tag:
    cmplw   1, 9, 23            # seven tags in already?
    rlwimi  31, 9, 4, 0, 27
    cmpwi   0, 12, 4096
    mr      9, 31
    bge-    1, group
    blt+    0, word
    b       finish
group:
    stw     31, 0(8)
    srwi    29, 12, 4
    addi    19, 12, 96
    subf    29, 29, 12
    mr      8, 7
    add     29, 26, 29
    addi    7, 7, 4
    li      9, 1
    cmplw   1, 7, 29            # no gain so far: give the page up early
    bgt-    1, giveup
1:  cmplw   1, 25, 19
    bge     1, 2f
    dcbt    3, 25
    addi    25, 25, 32
    b       1b
2:  blt+    0, word
    b       finish

lo_small:
    clrlwi. 0, 11, 16
    beq     0, 1f
    slwi    0, 11, 8            # RS
    li      31, 1
    rlwimi  0, 11, 0, 0, 15
    stw     0, 0(7)
    addi    7, 7, 3
    b       next
1:  srwi    0, 11, 16           # RP
    li      31, 3
    sth     0, 0(7)
    addi    7, 7, 2
    b       next
lo_near:
    slwi    0, 29, 8            # RD
    li      31, 2
    rlwimi  0, 11, 0, 0, 15
    stw     0, 0(7)
    addi    7, 7, 3
    b       next
hi_small:
    srwi.   0, 11, 16
    li      31, 12
    beq     0, lower            # P.
    stb     0, 0(7)             # S.
    addi    7, 7, 1
    li      31, 4
    bne     6, lower
    clrlwi. 0, 11, 16
    bne     0, lower
    li      31, 7               # SP
    b       next
hi_near:
    subf    0, 20, 11           # D.
    li      31, 8
    srwi    0, 0, 16
    stb     0, 0(7)
    addi    7, 7, 1
lower:
    beq     6, 1f
    beq     7, 2f
    sth     11, 0(7)            # .R
    addi    7, 7, 2
    b       next
1:  stb     11, 0(7)            # .S
    addi    7, 7, 1
    addi    31, 31, 1
    b       next
2:  stb     29, 0(7)            # .D
    addi    7, 7, 1
    addi    31, 31, 2
    b       next

    .balign 32
repeat:                         # the word was at offset r31 already?
    cmplw   0, 31, 12
    subf    30, 18, 12
    bge-    0, plain            # no, stale entry
    add     30, 3, 30           # also where the last match came from? Up to three words
    lwz     19, 0(30)           # from there cost nothing but their tags
    lwz     0, 4(30)
    cmplw   0, 19, 11
    bne-    0, far
    cmplw   0, 0, 22
    add     17, 3, 12
    bne     0, again
    lwz     0, 8(30)
    lwz     19, 8(17)
    cmplw   0, 0, 19
    lwz     0, 12(30)
    lwz     17, 12(17)
    bne     0, again
    cmplw   0, 0, 17
    beq     0, far
again:
    li      31, 15
    b       next
far:
    subfic  0, 12, 4096
    srwi    0, 0, 2             # words left in the page
    add     30, 3, 31
    add     24, 3, 12
    mtctr   0
    lwzu    0, 4(30)
    lwzu    10, 4(24)
    bdz     3f
1:  cmplw   0, 0, 10            # .. again one step ahead
    lwzu    0, 4(30)
    lwzu    10, 4(24)
    bne-    0, 2f
    bdnz    1b
    b       3f
2:  addi    24, 24, -4
3:  subf    24, 3, 24           # r24: offset behind the repeat
    subf    31, 31, 12          # distance in bytes
    subf    30, 12, 24          # length in bytes
    cmplwi  0, 30, 4
    cmplwi  1, 30, 256
    bne     0, 4f
    addi    0, 11, 0x0080       # one word: better as it is if that takes one byte
    cmplwi  0, 0, 0x100
    blt     0, single
    clrlwi. 0, 11, 16
    bne     0, 4f
    addis   0, 11, 0x0080
    cmplw   0, 0, 27
    blt     0, single
4:  mr      18, 31
    srwi    31, 31, 2
    addi    0, 30, -4
    rlwimi  31, 0, 8, 16, 21
    mr      12, 24
    bge-    1, 6f
    sth     31, 0(7)
    addi    7, 7, 2
5:  add     24, 3, 12
    li      31, 11
    lwz     11, 0(24)
    lwz     10, -4(24)
    mullw   30, 11, 28
    clrrwi  20, 10, 16
    rlwinm  30, 30, 11, 21, 30
    b       tag
6:  ori     31, 31, 0xfc00
    srwi    30, 30, 2
    sth     31, 0(7)
    addi    30, 30, -64
    sth     30, 2(7)
    addi    7, 7, 4
    b       5b
single:                         # .. put the registers back
    addi    0, 12, -4           # (offset 0 never gets here)
    lwzx    10, 3, 0
    mullw   24, 22, 28
    addis   0, 11, 0x0080
    cmplw   1, 0, 27
    b       plain

finish:
    li      0, 0
    cmplw   1, 9, 23
    sth     0, 0(7)
    li      31, 11
    addi    7, 7, 2
    rlwimi  31, 9, 4, 0, 27
    bge     1, 1f
    cntlzw  12, 31
    addi    0, 12, 1
    slw     31, 31, 0
1:  stw     31, 0(8)
    cmplw   0, 7, 5
    subf    3, 4, 7
    blt+    0, 2f
giveup:
    li      3, 0
2:  lmw     17, 16(1)
    addi    1, 1, 80
    blr
    .size cpage_pack, .-cpage_pack

# ---- void *cpage_unpack(const void *src, void *page) ----
# r0 the 4 bytes at r3, always loaded ahead   r3 source   r4 last word's place   r5 flags left
# r6 handler of the next token   r11 4 - distance of the last match   r7 last word   CTR tokens left in the group
# Handlers are 64 bytes apart, the table is aligned to 1 KB.
    .globl cpage_unpack
    .type cpage_unpack, @function
    .balign 32
cpage_unpack:
    mflr    12
    li      0, 128
    mr      8, 4
    mtctr   0
0:  dcbz    0, 8                # the whole page is ours: do not fetch what we overwrite
    addi    8, 8, 32
    bdnz    0b
    lis     6, table@ha
    lwz     0, 0(3)
    addi    6, 6, table@l
    addi    4, 4, -4
    li      7, 0
    li      10, 68
    li      11, 0
group8:
    mr      5, 0
    lwzu    0, 4(3)
    li      8, 8
    rlwimi  6, 5, 10, 22, 25
    mtctr   8
    slwi    5, 5, 4
    dcbt    3, 10
    mtlr    6
    blr

    .macro  NEXT                # top tag -> LR
    rlwimi  6, 5, 10, 22, 25
    slwi    5, 5, 4
    mtlr    6
    .endm
    .macro  GO
    bdnzlr+
    b       group8
    .endm
    .balign 1024
table:                          # 0 RR
    NEXT
    mr      7, 0
    stwu    0, 4(4)
    lwzu    0, 4(3)
    GO
    .balign 64                  # 1 RS
    NEXT
    srwi    7, 0, 8
    extsb   7, 7
    rlwimi  7, 0, 0, 0, 15
    lwzu    0, 3(3)
    stwu    7, 4(4)
    GO
    .balign 64                  # 2 RD
    NEXT
    srwi    9, 0, 8
    extsb   9, 9
    add     7, 7, 9
    rlwimi  7, 0, 0, 0, 15
    lwzu    0, 3(3)
    stwu    7, 4(4)
    GO
    .balign 64                  # 3 RP
    NEXT
    clrrwi  7, 0, 16
    lwzu    0, 2(3)
    stwu    7, 4(4)
    GO
    .balign 64                  # 4 SR
    NEXT
    srawi   7, 0, 8
    lwzu    0, 3(3)
    stwu    7, 4(4)
    GO
    .balign 64                  # 5 SS
    NEXT
    srawi   7, 0, 16
    lwzu    0, 2(3)
    extsb   9, 7
    rlwimi  9, 7, 8, 0, 15
    mr      7, 9
    stwu    9, 4(4)
    GO
    .balign 64                  # 6 SD
    NEXT
    srawi   9, 0, 16
    lwzu    0, 2(3)
    extsb   8, 9
    add     7, 7, 8
    rlwimi  7, 9, 8, 0, 15
    stwu    7, 4(4)
    GO
    .balign 64                  # 7 SP
    NEXT
    srawi   7, 0, 8
    lwzu    0, 1(3)
    clrrwi  7, 7, 16
    stwu    7, 4(4)
    GO
    .balign 64                  # 8 DR
    NEXT
    srawi   9, 0, 24
    slwi    9, 9, 16
    add     7, 7, 9
    rlwimi  7, 0, 24, 16, 31
    lwzu    0, 3(3)
    stwu    7, 4(4)
    GO
    .balign 64                  # 9 DS
    NEXT
    srawi   9, 0, 24
    srawi   8, 0, 16
    slwi    9, 9, 16
    lwzu    0, 2(3)
    extsb   8, 8
    add     7, 7, 9
    rlwimi  7, 8, 0, 16, 31
    stwu    7, 4(4)
    GO
    .balign 64                  # 10 DD
    NEXT
    srawi   9, 0, 24
    srawi   8, 0, 16
    slwi    9, 9, 16
    extsb   8, 8
    lwzu    0, 2(3)
    add     9, 7, 9
    add     7, 7, 8
    rlwimi  7, 9, 0, 0, 15
    stwu    7, 4(4)
    GO
    .balign 64                  # 11 match
    NEXT
    rlwinm. 9, 0, 18, 20, 29    # distance in bytes
    srwi    8, 0, 26            # length - 1
    subfic  11, 9, 4
    subf    9, 9, 4
    lwzu    0, 2(3)
    cmplwi  1, 8, 0
    beq-    0, done
    lwzu    7, 4(9)
    stwu    7, 4(4)
    bne     1, more
    GO
    .balign 64                  # 12 PR
    NEXT
    srwi    7, 0, 16
    lwzu    0, 2(3)
    stwu    7, 4(4)
    GO
    .balign 64                  # 13 PS
    NEXT
    srawi   7, 0, 24
    lwzu    0, 1(3)
    clrlwi  7, 7, 16
    stwu    7, 4(4)
    GO
    .balign 64                  # 14 PD
    NEXT
    srawi   9, 0, 24
    lwzu    0, 1(3)
    add     7, 7, 9
    clrlwi  7, 7, 16
    stwu    7, 4(4)
    GO
    .balign 64                  # 15 one word from the distance of the last match
    NEXT
    lwzx    7, 4, 11
    stwu    7, 4(4)
    GO
more:                           # r8 words to go, from behind r9 to behind r4
    subf    10, 9, 4
    cmplwi  0, 8, 63
    cmpwi   1, 10, 4
    li      10, 68
    beq-    0, longer
copy:
    beq     1, fill
    andi.   10, 8, 1
    srwi    8, 8, 1
    cmpwi   1, 8, 0
    li      10, 68
    beq     1, 2f
1:  lwz     7, 4(9)             # distance 2 and up: pairs do not overlap
    addi    8, 8, -1
    lwzu    10, 8(9)
    cmpwi   1, 8, 0
    stw     7, 4(4)
    stwu    10, 8(4)
    bne     1, 1b
    mr      7, 10
    li      10, 68
    beq     0, 3f
2:  lwz     7, 4(9)
    stwu    7, 4(4)
3:  GO
fill:                           # one word over and over
    cmpwi   1, 7, 0
    slwi    8, 8, 2
    bne     1, 1f
    add     4, 4, 8             # zeros are there already
    GO
1:  addic.  8, 8, -4
    stwu    7, 4(4)
    bne     0, 1b
    GO
longer:
    srwi    10, 0, 16
    lwzu    0, 2(3)
    add     8, 8, 10
    li      10, 68
    b       copy
done:
    mtlr    12
    addi    3, 4, 4
    blr
    .size cpage_unpack, .-cpage_unpack
