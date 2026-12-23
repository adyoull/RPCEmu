        @ SPDX-License-Identifier: GPL-2.0-or-later
        @ Optional guest-only keyboard regression module. Show internal key
        @ numbers in hex while a key is down. Return to exit.
        .text
module: .word 0,0,0,0,title,help,table,0,0,0,0,0,flags
flags:  .word 1
title:  .asciz "RPCKeyScan"
help:   .asciz "RPCKeyScan\t0.01 (21 Dec 2026)"
        .align 2
table:  .asciz "RPCScan"
        .align 2
        .word run,0,0,syntax
        .byte 0
syntax: .asciz "*RPCScan"
hex:    .ascii "0123456789ABCDEF"
        .align 2
run:
        stmfd sp!,{r0-r8,lr}
        mov r6,#73
        adr r7,hex
again:
        mov r4,#9
scan:
        mov r0,#121
        orr r1,r4,#128
        swi 0x20006
        cmp r1,#255
        beq down
        add r4,r4,#1
        cmp r4,#128
        blo scan
        mov r6,#0
        b again
down:
        cmp r4,r6
        beq again
        cmp r4,#73
        beq done
        mov r6,r4
        ldrb r0,[r7,r4,lsr #4]
        swi 0x20000
        and r0,r4,#15
        ldrb r0,[r7,r0]
        swi 0x20000
        mov r0,#32
        swi 0x20000
        b again
done:
        swi 0x20003
        cmp r0,r0
        ldmfd sp!,{r0-r8,pc}
