@ SPDX-License-Identifier: GPL-2.0-or-later
@ Test-only RPCScan command, run by the netcli probe after desktop boot.
        .text
module: .word 0,0,0,0,title,help,table,0,0,0,0,0,flags
flags:  .word 1
title:  .asciz "RPCNetCheck"
help:   .asciz "RPCNetCheck\t0.01"
        .align 2
table:  .asciz "RPCScan"
        .align 2
        .word run,0,0,syntax
        .byte 0
syntax: .asciz "*RPCScan"
cmd:    .asciz "DHCPExecute -e -b -w -p rpcem0"
more:   .asciz "Show Inet$*"
        .align 2
run:
        stmfd sp!,{r0-r8,lr}
        adr r0,cmd
        swi 0x20005
        bvc next
        add r0,r0,#4
        swi 0x20002
        swi 0x20003
next:
        adr r0,more
        swi 0x20005
        bvc done
        add r0,r0,#4
        swi 0x20002
done:
        swi 0x20003
        @ Count DRAM and VRAM separately using the guest's physical map.
        mov r6,#1
measure:
        mov r0,r6,lsl #8
        orr r0,r0,#8
        swi 0x20068             @ XOS_Memory 8
        bvs finish
        mul r5,r1,r2
        mov r0,r5,lsr #20
        sub sp,sp,#16
        mov r1,sp
        mov r2,#16
        swi 0x200d8             @ XOS_ConvertCardinal4
        bvs release
        cmp r6,#1
        adreq r0,dram
        adrne r0,vram
        swi 0x20002
        mov r0,sp
        swi 0x20002
        adr r0,units
        swi 0x20002
        swi 0x20003
release:
        add sp,sp,#16
        add r6,r6,#1
        cmp r6,#2
        beq measure
finish:
        cmp r0,r0
        ldmfd sp!,{r0-r8,pc}
dram:   .asciz "Guest RAM      "
vram:   .asciz "Guest VRAM     "
units:  .asciz " MiB"
        .align 2

