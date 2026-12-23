@ SPDX-License-Identifier: GPL-2.0-or-later
@ Test-only RPCScan command, run by the netcli probe after desktop boot.
        .text
module: .word 0,0,0,0,title,help,table,0,0,0,0,0,flags
flags:  .word 1
title:  .asciz "RPCShareCheck"
help:   .asciz "RPCShareCheck\t0.01"
        .align 2
table:  .asciz "RPCScan"
        .align 2
        .word run,0,0,syntax
        .byte 0
syntax: .asciz "*RPCScan"
commands:
        .asciz "DHCPExecute -e -b -w -p rpcem0"
        .ifdef CLIENT
        .asciz "Set RPCRead$Ready 1"
        .byte 0
flag:   .asciz "RPCRead$Ready"
read:   .asciz "Type Share::TestDisc.$.ReadMe"
        .else
        .asciz "Share HostFS::HostFS.$.Trial TestDisc -readonly"
        .asciz "Shares"
        .endif
        .byte 0
        .align 2
run:
        stmfd sp!,{r0-r8,lr}
        adrl r5,commands
        .ifdef CLIENT
        sub sp,sp,#16
        adrl r0,flag
        mov r1,sp
        mov r2,#16
        mov r3,#0
        mov r4,#3
        swi 0x20023
        add sp,sp,#16
        adrvc r5,read
        .endif
again:
        mov r0,r5
        swi 0x20005
        bvc skip
        add r0,r0,#4
        swi 0x20002
        swi 0x20003
skip:
        ldrb r1,[r5],#1
        cmp r1,#0
        bne skip
        ldrb r1,[r5]
        cmp r1,#0
        bne again
        swi 0x20003
        cmp r0,r0
        ldmfd sp!,{r0-r8,pc}
