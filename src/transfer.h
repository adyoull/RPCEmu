/* SPDX-License-Identifier: GPL-2.0-or-later
 * Counted LDMIA/STMIA loops. Called only from the taken back edge, after
 * the interpreter has already executed an iteration. Never cache pointers
 * into guest RAM or patch guest code. The generated kernel is specialised
 * by register count; the decoded block provides the register allocation.
 */
#ifdef __riscos__
typedef void (*TransferFn)(const uint32_t *,uint32_t *,unsigned,uint32_t *);
static TransferFn transfer_compile(unsigned words){
    /* r0,r1 = checked host addresses, r2 = bounded iterations (1..49),
     * r3 = destination in the guest register array. Preserve SL and FP.
     * Save LR before using it as the eighth temporary and restore it
     * before returning. Only fixed host register lists can be emitted. */
    static const uint32_t masks[]={0,0x10,0x30,0x70,0xf0,0x1f0,0x3f0,0x13f0,0x53f0};
    static uint32_t code[9][8];
    static TransferFn entry[9];
    if(!words || words>8)return NULL;
    if(entry[words])return entry[words];
    uint32_t *out=code[words],mask=masks[words];
    out[0]=0xe92d53f0;       /* push {r4-r9,ip,lr} */
    out[1]=0xe8b00000u|mask; /* ldmia r0!,{...} */
    out[2]=0xe8a10000u|mask; /* stmia r1!,{...} */
    out[3]=0xe2522001;       /* subs r2,r2,#1 */
    out[4]=0x1afffffb;       /* bne to word 1 */
    out[5]=0xe8830000u|mask; /* stmia r3,{...}: final register values */
    out[6]=0xe8bd53f0;       /* pop {r4-r9,ip,lr} */
    out[7]=0xe12fff1e;       /* bx lr */
    if(_swix(OS_SynchroniseCodeAreas,_INR(0,2),1,out,out+7))return NULL;
    native_compiles++;
    return entry[words]=(TransferFn)out;
}
#endif

static unsigned transfer_run(const uint32_t *src,uint32_t pc,unsigned budget){
    if(budget<4 || budget>199 || (pc&4095)>4080 || arm.event)return 0;
    uint32_t load=src[0],store=src[1],sub=src[2];
    if((load&0xfff00000u)!=0xe8b00000u ||
       (store&0xfff00000u)!=0xe8a00000u ||
       (sub&0xfff00f00u)!=0xe2500000u || src[3]!=0x1afffffbu)return 0;
    unsigned from=(load>>16)&15,to=(store>>16)&15,count=(sub>>16)&15;
    unsigned step=sub&255,mask=load&65535;
    /* Only contiguous lists of general registers. The two base registers
     * and subtract destination are live between iterations. */
    if(!mask || mask!= (store&65535) || (mask&0x8000) ||
       from==15 || to==15 || count==15 || from==to || from==count ||
       to==count || count!=((sub>>12)&15) || !step ||
       (mask&((1u<<from)|(1u<<to)|(1u<<count))))return 0;
    unsigned first=__builtin_ctz(mask),list=mask>>first;
    if(list>255 || (list&(list+1)))return 0;
    unsigned words=32-__builtin_clz(list),bytes=words*4;
    uint32_t a=arm.reg[from],b=arm.reg[to],left=arm.reg[count];
    if((a|b)&3)return 0;
    uintptr_t read=vraddrl[a>>12],write=vwaddrl[b>>12];
    if((read&1) || (write&3))return 0;
    unsigned n=budget/4;
    /* Stop before any transfer that would need a second translation.
     * A non-divisible or wrapping counter is safe up to this small
     * budget: n*step is always less than 2^32. */
    unsigned room=4096-((a&4095)>(b&4095)?(a&4095):(b&4095));
    if(n*bytes>room)n=room/bytes;
    if(left && left<=n*step && !(left%step))n=left/step;
    if(!n)return 0;
    unsigned len=n*bytes;
    uintptr_t dst=write+b,code=(uintptr_t)src;
    /* Compare host addresses so MMU aliases cannot modify these four
     * instructions between iterations. Other code is rechecked on entry. */
    if(dst-code<16 || code-dst<len)return 0;
    const uint32_t *in=(const uint32_t *)(read+a);
    uint32_t *out=(uint32_t *)dst;
#ifdef __riscos__
    TransferFn fn=transfer_compile(words);
    if(!fn)return 0;
    fn(in,out,n,arm.reg+first);
    native_copy_slots+=4*n;
    native_copy_bytes+=len;
    native_slots+=4*n;
    if(cpsr==15)native26_slots+=4*n;
#else
    /* Host reference preserves the order of overlapping guest accesses. */
    for(unsigned j=0;j<n;j++){
        memcpy(arm.reg+first,in+j*words,bytes);
        memcpy(out+j*words,arm.reg+first,bytes);
    }
#endif
    arm.reg[from]=a+len;
    arm.reg[to]=b+len;
    left-=n*step;
    arm.reg[count]=left;
    arm_flags_sub(left+step,step,left);
    uint32_t next=pc+(left?0:16);
    arm.reg[15]=((next+4)&arm.r15_mask)|(arm.reg[15]&~arm.r15_mask);
    return 4*n;
}
