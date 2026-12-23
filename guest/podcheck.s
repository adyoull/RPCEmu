        @ SPDX-License-Identifier: GPL-2.0-or-later
        @ Optional guest-only example for Modules.Order. It has no commands
        @ and makes no writes. Catalogue Welcome as soon as RISC OS calls init.
        .text
module:
        .word 0, init-module, 0, 0
        .word title-module, help-module, 0, 0
        .word 0, 0, 0, 0, flags-module
flags:  .word 1
title:  .asciz "NativePodCheck"
help:   .asciz "NativePodCheck\t0.01 (21 Dec 2026)"
path:   .asciz "HostFS::HostFS.$.Welcome"
        .align 2
init:
        stmfd sp!,{r0-r6,lr}
        mov r0,#5
        adr r1,path
        swi 0x20008             @ XOS_File 5, read catalogue information
        cmp r0,r0              @ missing Welcome must not abort startup
        ldmfd sp!,{r0-r6,pc}
