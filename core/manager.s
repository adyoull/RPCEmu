@ SPDX-License-Identifier: GPL-2.0-or-later
@ CoreManager development ABI 0.02. Read-only provider discovery.
@ Build without relocation or writable globals. No hardware access.
.syntax unified
.arm
.section .text
.global header
header:
 .word 0,0,0,0,title-header,help-header,0
 .word 0x5ff40,entry-header,names-header,0,0,flags-header
flags: .word 1
title: .asciz "CoreManager"
help: .asciz "CoreManager\t0.02 (20 Dec 2026)"
names:
 .asciz "CoreManager","Enumerate","Claim","Start","Stop","Status","Allocate","Signal","Release",""
mwc: .asciz "MWC_Info"
.align 2
blocked:
 .word 0
 .asciz "CoreManager: execution disabled in discovery build"
.align 2
unknown:
 .word 0x1e6
 .asciz "Unknown CoreManager SWI"
.align 2
entry:
 stmfd sp!,{r4-r12,lr}
 cmp r11,#0
 beq discover
 cmp r11,#4
 beq discover
 cmp r11,#8
 adrlo r0,blocked
 adrhs r0,unknown
 mov r4,#0x80000000
 cmp r4,#1                 @ signed overflow sets V
 ldmfd sp!,{r4-r12,pc}
discover:
 adr r1,mwc
 svc 0x20039               @ XOS_SWINumberFromString
 bvs absent
 str r0,[sp,#-8]!          @ preserve expected SWI number across provider call
 mov r12,r0
 orr r12,r12,#0x20000
 mov r0,#0
 svc 0x20071               @ XOS_CallASWIR12
 ldr r10,[sp],#8
 bvs absent
 cmp r7,r10
 bne absent
 cmp r0,#2
 blt absent
 cmp r2,#0
 ble absent
 cmp r1,#1
 blo absent
 cmp r1,#3                 @ Pi 4 has at most three workers
 bhi absent
 cmp r6,#1
 bhi absent
 cmp r8,#1
 blt absent
 mov r2,r0                 @ provider version
 mov r3,r8                 @ interface level
 mov r0,#1                 @ provider present; r1 advertised count
 b done
absent:
 mov r0,#0
 mov r1,#0
 mov r2,#0
 mov r3,#0
done:
 cmp r0,r0                 @ V clear
 ldmfd sp!,{r4-r12,pc}
