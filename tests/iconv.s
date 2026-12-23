@ SPDX-License-Identifier: GPL-2.0-or-later
@ Optional 5.30 guest check. Use the Iconv module from a local NetSurf ZIP.
        .text
module: .word 0,0,0,0,title,help,table,0,0,0,0,0,flags
flags:  .word 1
title:  .asciz "RPCFSCheck"
help:   .asciz "RPCFSCheck\t0.01"
        .align 2
table:  .asciz "RPCScan"
        .align 2
        .word run,0,0,syntax
        .byte 0
syntax: .asciz "*RPCScan"
setup:  .asciz "Set Unicode$Path HostFS::HostFS.$.!Unicode."
leaf:   .asciz "HostFS::HostFS.$.!Unicode.Encodings.ISO2022.G96.41*"
from:   .asciz "UTF-8"
to:     .asciz "ISO-8859-1//TRANSLIT"
msg:    .byte 0x43,0x61,0x66,0xc3,0xa9
pass:   .asciz "PASS  HostFS 41* lookup and Iconv UTF-8 to Latin1"
fail:   .asciz "FAIL  Missing 41[Lat1] or wrong conversion"
        .align 2
run:
        stmfd sp!,{r0-r8,lr}
        sub sp,sp,#16
        adrl r0,setup
        swi 0x20005
        bvs error
        mov r0,#11
        adrl r1,iconv
        ldr r2,iconv_size
        swi 0x2001e             @ XOS_Module, copy to RMA and initialise
        bvs error
        mov r0,#17
        adrl r1,leaf
        swi 0x20008
        bvs error
        cmp r0,#1
        cmpeq r4,#192
        bne wrong
        adrl r0,to
        adrl r1,from
        swi 0x77540
        bvs error
        mov r6,r0
        adrl r1,msg
        mov r2,#5
        mov r3,sp
        mov r4,#16
        swi 0x77543
        bvs error
        mov r0,r6
        swi 0x77542
        bvs error
        ldr r0,[sp]
        ldr r1,=0xe9666143
        cmp r0,r1
        bne wrong
        adrl r0,pass
        b print
wrong:  adr r0,fail
        b print
error:  add r0,r0,#4
print:  swi 0x20002
        swi 0x20003
        add sp,sp,#16
        cmp r0,r0
        ldmfd sp!,{r0-r8,pc}
        .ltorg
        .align 2
iconv_size: .word iconvend-iconv
iconv:  .incbin "Iconv"
iconvend:
        .align 2
