@ SPDX-License-Identifier: GPL-2.0-or-later
@ Guest-only module for a disposable test machine. FileSwitch closes
@ the open HostFS handle, then sends its shutdown notification.
        .text
module: .word 0,0,0,0,title,help,table,0,0,0,0,0,flags
flags:  .word 1
title:  .asciz "HostShutdownTest"
help:   .asciz "HostShutdownTest\t0.01"
        .align 2
table:  .asciz "RPCScan"
        .align 2
        .word run,0,0,syntax
        .byte 0
syntax: .asciz "*RPCScan"
path:   .asciz "HostFS::HostFS.$.Welcome"
        .align 2
run:
        stmfd sp!,{r0-r9,lr}
        mov r0,#0x4f
        adr r1,path
        swi 0x2000d                   @ XOS_Find, open for input
        bvs done
        cmp r0,#0
        beq done
        mov r0,#23
        swi 0x20029                   @ XOS_FSControl, ShutDown
        bvs done
        mov r0,#0x4f
        adr r1,path
        swi 0x2000d                   @ Must still be usable afterwards
        bvs done
        cmp r0,#0
        beq done
        mov r1,r0
        mov r0,#0
        swi 0x2000a                   @ XOS_BGet, one byte on success
        mov r0,#0
        swi 0x2000d
done:
        cmp r0,r0
        ldmfd sp!,{r0-r9,pc}
