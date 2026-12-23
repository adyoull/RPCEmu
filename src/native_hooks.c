/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native Wimp target. No debugger, OHCI, VNC or extended framebuffer card. */
#include "rpcemu.h"
#include "gfxcard.h"
#include "usb_ohci.h"
int rpcemu_host_cursor_available;
#ifndef RPCEMU_NO_DEBUGGER
int debugger_hook_active;
int debugger_instruction_hook(uint32_t pc,uint32_t opcode){return 0;}
void debugger_after_instruction(uint32_t pc,uint32_t opcode){}
void debugger_memory_access(uint32_t a,uint32_t n,int wr,uint32_t val){}
#endif
void debugger_exception_hook(uint32_t mode,uint32_t addr,uint32_t pc){}
int debugger_bad_mode(uint32_t mode,uint32_t pc){return 0;}
void fdc_activity_increment(void){}
void usb_ohci_frame(void){}
uint8_t *gfxcard_dirty, *gfxcard_fb;
uint32_t gfxcard_fb_phys;
void gfxcard_dirty_all(void){}
int gfxcard_take_dirty_rows(unsigned *lo,unsigned *hi){return 0;}
int gfxcard_frame(GfxCardFrame *frame){return 0;}
const uint32_t *gfxcard_palette(void){return NULL;}
int rpcemu_vnc_active(void){return 0;}
void rpcemu_pointer_shape(const uint8_t *bits,int stride,const uint32_t *pal,
                          int w,int h,int x,int y,int visible,int side){}
