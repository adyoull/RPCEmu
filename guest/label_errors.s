@ SPDX-License-Identifier: GPL-2.0-or-later
@ HostFS op 9: turn R9 into an error block in R0 for both guest modules.
label_error:
    cmp r9, #0xc9           @ PROTECTED
    adreq r0, label_protected
    moveq pc, lr
    cmp r9, #0xcc           @ BAD_LABEL
    adreq r0, label_invalid
    adrne r0, label_save_failed
    mov pc, lr
label_protected:
    .int 0
    .string "HostFS is read-only. Stop this machine, tick HostFS writes in RPCEmu Choices and start it again."
    .align
label_invalid:
    .int 0
    .string "Use 1-10 letters, digits, hyphens or underscores. Shared is reserved."
    .align
label_save_failed:
    .int 0
    .string "Cannot save the disc name. Check free space and write access to the machine folder on the host."
    .align
