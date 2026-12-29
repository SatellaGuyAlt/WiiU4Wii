 .globl _start
_start: b 1f
 mtspr 1011,0
1: b 1b
 .balign 32
 .space 64
