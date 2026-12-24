@ SPDX-License-Identifier: GPL-2.0-or-later
@ No floating-point arguments or results. Assemble with the application ABI.
@ Private leaf routine for the Pi 4. Called only with a live VFP context
@ and a positive multiple of four pixels, bounded by the current DMA page.
        .syntax unified
        .arm
        .fpu neon
        .text
        .balign 4
        .global vidc_neon_copy
        .type vidc_neon_copy, %function
vidc_neon_copy:
1:      vld1.8 {d0-d1}, [r1]!
        vbic.i32 q0, #0xff000000
        vst1.32 {d0-d1}, [r0]!
        subs r2, r2, #4
        bne 1b
        bx lr
        .size vidc_neon_copy, .-vidc_neon_copy

@ A strip of seven shifted words. r0 points to eight input words
@ (previous carry and seven new words). Only seven outputs are stored.
        .balign 4
        .global rpc_shift7
        .type rpc_shift7, %function
rpc_shift7:
        vld1.32 {d0-d3}, [r0]
        vext.32 q2, q0, q1, #1
        vext.32 q3, q1, q1, #1
        rsb r2,r2,#0
        vdup.32 q8,r2
        vdup.32 q9,r3
        vshl.u32 q0,q0,q8
        vshl.u32 q1,q1,q8
        vshl.u32 q2,q2,q9
        vshl.u32 q3,q3,q9
        vorr q0,q0,q2
        vorr q1,q1,q3
        vst1.32 {d0-d2}, [r1]!
        vst1.32 {d3[0]}, [r1]
        bx lr
        .size rpc_shift7, .-rpc_shift7

@ Apply the mask to the old background, then OR in premasked pixels.
@ r0 destination, r1 source, r2 mask, r3 positive multiple of four words.
        .balign 4
        .global rpc_mask4
        .type rpc_mask4, %function
rpc_mask4:
1:      vld1.32 {d0-d1}, [r0]
        vld1.32 {d2-d3}, [r1]!
        vld1.32 {d4-d5}, [r2]!
        vbic q0,q0,q2
        vorr q0,q0,q1
        vst1.32 {d0-d1}, [r0]!
        subs r3,r3,#4
        bne 1b
        bx lr
        .size rpc_mask4, .-rpc_mask4

@ APCS frame for a checked pair of compiled straight-line spans.
@ The second span returns straight to the dispatcher. No patching or
@ permanent references to cache entries survive eviction.
        .balign 4
        .global rpc_link_pair
        .type rpc_link_pair, %function
rpc_link_pair:
        push {r4-r6, lr}
        mov ip,r0
        mov r4,r1
        mov r5,r2
        mov r6,r3
        mov r0,r5
        blx ip
        mov ip,r4
        mov r0,r5
        mov r3,r6
        pop {r4-r6, lr}
        bx ip
        .size rpc_link_pair, .-rpc_link_pair
