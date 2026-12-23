/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "iomd.h"
unsigned timer_wait_slots,fill_slots,fill_bytes;

/* STRB latch, LDRB low, TEQ against the previous low byte, BEQ back.
 * This port accounts time only at the end of a 200-slot interval.
 * If the latch already holds the current counter, nothing can change
 * before that boundary. Never suppress the first read of a changed
 * timer, or infer that a virtual address is a timer from its value. */
static unsigned timer_wait(const uint32_t *src,uint32_t pc,unsigned budget){
    if(budget<4 || (pc&4095)>4080 || arm.event ||
       (src[0]&0xfff00fff)!=0xe5c0004c || (src[1]&0xfff00fff)!=0xe5d00040 ||
       (src[2]&0xfff0fff0)!=0xe1300000 || src[3]!=0x0afffffb)return 0;
    unsigned base=src[0]>>16&15,rd=src[1]>>12&15,other=src[2]&15;
    if(base==15 || rd==15 || other==15 || base==rd ||
       (src[1]>>16&15)!=base || (src[2]>>16&15)!=rd ||
       (arm.reg[base]&4095) || (*pcpsr&(NFLAG|ZFLAG))!=ZFLAG ||
       arm.reg[rd]!=arm.reg[other] || !mem_is_timer_page(arm.reg[base]) ||
       !iomd_timer0_stable(arm.reg[rd]))return 0;
    unsigned slots=budget&~3u;
    timer_wait_slots+=slots;
    return slots;
}

#ifdef __riscos__
/* Load a contiguous guest register list once, then emit two stores for
 * each complete CS/HI iteration. The C dispatcher handles the tail. */
typedef void (*FillFn)(uint32_t *,unsigned,const uint32_t *);
static FillFn compile_fill(unsigned words){
    static const uint32_t masks[]={0,0x10,0x30,0x70,0xf0,0x1f0,0x3f0,0x13f0,0x53f0};
    static uint32_t code[9][8];
    static FillFn entry[9];
    if(!words || words>8)return NULL;
    if(entry[words])return entry[words];
    uint32_t *out=code[words],mask=masks[words];
    out[0]=0xe92d53f0;       /* push {r4-r9,ip,lr} */
    out[1]=0xe8920000u|mask; /* ldmia r2,{...} */
    out[2]=0xe8a00000u|mask; /* stmia r0!,{...} */
    out[3]=out[2];
    out[4]=0xe2511001;       /* subs r1,r1,#1 */
    out[5]=0x1afffffb;       /* bne to word 2 */
    out[6]=0xe8bd53f0;
    out[7]=0xe12fff1e;
    if(_swix(OS_SynchroniseCodeAreas,_INR(0,2),1,out,out+7))return NULL;
    native_compiles++;
    return entry[words]=(FillFn)out;
}
#endif

static unsigned fill_run(const uint32_t *src,uint32_t pc,unsigned budget){
    if(budget<4 || budget>199 || arm.event || (pc&4095)>4080 ||
       (*pcpsr&(CFLAG|ZFLAG))!=CFLAG ||
       (src[0]&0xfff00000)!=0x28a00000 || src[1]!=(src[0]^0xa0000000u) ||
       (src[2]&0xfff00fffu)!=0xe2500002u || src[3]!=0x2afffffbu)return 0;
    unsigned dest=(src[0]>>16)&15,count=(src[2]>>16)&15,mask=src[0]&65535;
    if(!mask || (mask&0x8000) || dest==15 || count==15 || dest==count ||
       count!=((src[2]>>12)&15) || (mask&((1u<<dest)|(1u<<count))))return 0;
    unsigned first=__builtin_ctz(mask),list=mask>>first;
    if(list>255 || (list&(list+1)))return 0;
    unsigned words=32-__builtin_clz(list),stride=words*8;
    uint32_t addr=arm.reg[dest],left=arm.reg[count];
    /* As in arm_store_multiple and mem_write32, the data address
     * indexes the full 20-bit page table even for a 26-bit PC. Never
     * mask it down to the program counter or alter the mapping. */
    if(addr&3)return 0;
    uintptr_t base=vwaddrl[addr>>12];
    if(base&3)return 0;
    unsigned n=budget/4,room=(4096-(addr&4095))/stride;
    if(n>room)n=room;
    if(n>left/2)n=left/2;
    if(!n)return 0;
    unsigned length=n*stride;
    uintptr_t dst=base+addr,code=(uintptr_t)src;
    if(dst-code<16 || code-dst<length)return 0;
    uint32_t *out=(uint32_t *)dst;
#ifdef __riscos__
    FillFn fn=compile_fill(words);
    if(!fn)return 0;
    fn(out,n,arm.reg+first);
    native_slots+=4*n;
    if(cpsr==15)native26_slots+=4*n;
#else
    for(unsigned j=0;j<n*2;j++)memcpy(out+j*words,arm.reg+first,4*words);
#endif
    fill_slots+=4*n;fill_bytes+=length;
    arm.reg[dest]=addr+length;
    left-=n*2;arm.reg[count]=left;
    arm_flags_sub(left+2,2,left);
    /* No borrow on the last SUBS. If Z is set, HI must be skipped
     * next time, so return to the normal conditional dispatcher. */
    arm.reg[15]=((pc+4)&arm.r15_mask)|(arm.reg[15]&~arm.r15_mask);
    return 4*n;
}
