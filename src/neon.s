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
