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

@ 16 bpp to 32 bpp, 1:5:5:5 through three 32-byte tables (red, green and
@ blue) made from the guest's palette. r0 destination, r1 source,
@ r2 positive multiple of eight pixels, r3 tables.
        .balign 4
        .global vidc_neon_deep
        .type vidc_neon_deep, %function
vidc_neon_deep:
        vld1.8 {d16-d19}, [r3]!
        vld1.8 {d20-d23}, [r3]!
        vld1.8 {d24-d27}, [r3]
        vmov.i8 d28, #31
        vmov.i8 d7, #0
1:      vld1.16 {d0-d1}, [r1]!
        pld [r1, #128]
        vmovn.i16 d2, q0
        vshrn.i16 d3, q0, #5
        vshrn.i16 d29, q0, #8
        vand d2, d2, d28
        vand d3, d3, d28
        vshr.u8 d29, d29, #2
        vand d29, d29, d28
        vtbl.8 d4, {d16-d19}, d2
        vtbl.8 d5, {d20-d23}, d3
        vtbl.8 d6, {d24-d27}, d29
        subs r2, r2, #8
        vst4.8 {d4-d7}, [r0]!
        bne 1b
        bx lr
        .size vidc_neon_deep, .-vidc_neon_deep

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
