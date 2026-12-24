/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native trial: ordinary LDM/STM at any PC. arm_exec has already tested
 * the predicate and calculated the lowest address and final base. Only
 * the register mask and direction affect the generated leaf routine.
 * No cached host address, MMU mapping or guest code pointer survives.
 */
unsigned native_ldm,native_stm,native_multi_words;
#ifdef __riscos__
typedef void (*MultiFn)(uint32_t *,uint32_t *);
enum { MULTI_WORDS=24, MULTI_CAPACITY=1024, MULTI_HOT=8 };
typedef struct {
    unsigned key;
    uint32_t code[MULTI_WORDS];
} MultiEntry;
static MultiEntry multi_cache[MULTI_CAPACITY];
/* Each list/direction has its own 16-bit slot: a cold hit count below
 * MULTI_HOT, otherwise a biased index into the bounded code arena. */
static uint16_t multi_index[65536];
static unsigned multi_next;

/* r0 points to the guest register file, r1 to the translated span.
 * Gather/scatter sparse lists with fixed offsets. Dense lists need only
 * a pair of LDMIA/STMIA instructions per group of up to eight words.
 * Guest register numbers NEVER become host register mask bits. */
static MultiFn multi_compile(MultiEntry *entry,unsigned mask,int load){
    if(!mask || mask>0x7fff)return NULL;
    uint32_t *out=entry->code;
    unsigned n=0,words=arm_ldm_stm_offset(mask)/4;
    unsigned save=words<=2?0:words<=4?0x30:words<=6?0xf0:0x3f0;
    if(save)out[n++]=0xe92d0000u|save; /* preserve r4-r9 as needed */
    while(mask){
        unsigned reg[8],k=0;
        do{
            reg[k++]=__builtin_ctz(mask);
            mask&=mask-1;
        }while(k<8 && mask);
        /* At most 15 data offsets, two memory moves and push/pop/return. */
        if(n+k+1+2>MULTI_WORDS)return NULL;
        unsigned temps=((1u<<k)-1)<<2; /* r2 ... r9 */
        if(load)out[n++]=0xe8b10000u|temps; /* ldmia r1!,{...} */
        if(k>=2 && reg[k-1]-reg[0]==k-1){
            unsigned base=0;
            if(reg[0]){
                out[n++]=0xe280c000u|reg[0]*4; /* add ip,r0,#offset */
                base=12;
            }
            out[n++]=(load?0xe8800000u:0xe8900000u)|(base<<16)|temps;
        }else{
            for(unsigned i=0;i<k;i++)
                out[n++]=(load?0xe5800000u:0xe5900000u)|((i+2)<<12)|(reg[i]*4);
        }
        if(!load)out[n++]=0xe8a10000u|temps; /* stmia r1!,{...} */
    }
    if(save)out[n++]=0xe8bd0000u|save;
    out[n++]=0xe12fff1e; /* bx lr */
    if(_swix(OS_SynchroniseCodeAreas,_INR(0,2),1,out,out+n-1))return NULL;
    native_compiles++;
    return (MultiFn)out;
}
static inline MultiFn multi_lookup(unsigned mask,int load){
    unsigned key=mask|((unsigned)load<<15);
    unsigned slot=multi_index[key];
    if(slot>=MULTI_HOT)return (MultiFn)multi_cache[slot-MULTI_HOT].code;
    if(slot+1<MULTI_HOT){
        multi_index[key]=slot+1;
        return NULL;
    }
    unsigned index=multi_next++&(MULTI_CAPACITY-1);
    MultiEntry *entry=multi_cache+index;
    /* No native code references another routine. Invalidate the old
     * owner before reuse and publish only after synchronisation. */
    multi_index[entry->key]=0;
    entry->key=0;
    multi_index[key]=0;
    MultiFn fn=multi_compile(entry,mask,load);
    if(fn){
        entry->key=key;
        multi_index[key]=MULTI_HOT+index;
    }
    return fn;
}
#endif

/* Decline before touching guest state. Normal dispatch then handles
 * writeback timing, banked transfers, memory faults and device accesses. */
static int multi_run(uint32_t w,uint32_t addr,uint32_t wb,unsigned bytes){
    unsigned rn=(w>>16)&15,mask=w&0x7fff;
    int load=(w>>20)&1;
    if(!native_enabled || arm.event || (w&(1u<<22)) || rn==15 ||
       (mask&(mask-1))==0 || ((w&(1u<<21)) && (mask&(1u<<rn))) ||
       (addr&3) || (addr&4095)+bytes>4096)return 0;
    uintptr_t base=load?vraddrl[addr>>12]:vwaddrl[addr>>12];
    if(base&(load?1:3))return 0;
    uint32_t *mem=(uint32_t *)(base+addr);
    /* A short list is cheaper to gather directly than to compile and call.
     * Both maps have been checked for the entire span. The base cannot
     * alias a writeback destination. Visit registers in ascending order. */
    if(bytes<=16 && !(w&0x8000)){
        unsigned first=__builtin_ctz(mask),last=31-__builtin_clz(mask);
        unsigned end=(bytes>>2)-1;
        if(load){
            arm.reg[first]=mem[0];
            if(end>1)arm.reg[__builtin_ctz(mask&(mask-1))]=mem[1];
            if(end>2)arm.reg[31-__builtin_clz(mask^(1u<<last))]=mem[2];
            arm.reg[last]=mem[end];
        }else{
            mem[0]=arm.reg[first];
            if(end>1)mem[1]=arm.reg[__builtin_ctz(mask&(mask-1))];
            if(end>2)mem[2]=arm.reg[31-__builtin_clz(mask^(1u<<last))];
            mem[end]=arm.reg[last];
        }
        if(w&(1u<<21))arm.reg[rn]=wb;
        return 1;
    }
    /* No code is held across this operation. The next instruction is
     * fetched afresh and loop_lookup revalidates any affected blocks. */
#ifdef __riscos__
    MultiFn fn=multi_lookup(mask,load);
    if(!fn)return 0;
    fn(arm.reg,mem);
    native_slots++;
    if(cpsr==15)native26_slots++;
    if(load)native_ldm++;else native_stm++;
    native_multi_words+=bytes/4;
#else
    /* Portable model for the differential probe. */
    unsigned j=0;
    for(unsigned m=mask;m;m&=m-1){
        unsigned reg=__builtin_ctz(m);
        if(load)arm.reg[reg]=mem[j];else mem[j]=arm.reg[reg];
        j++;
    }
#endif
    /* PC is always last. Keep the 26-bit status/mode field and account
     * for the final +4 in arm_exec. S-bit returns never reach here. */
    if(w&0x8000){
        uint32_t *last=mem+bytes/4-1;
        if(load)arm.reg[15]=(arm.reg[15]&~arm.r15_mask)|((*last+4)&arm.r15_mask);
        else *last=arm.reg[15]+arm.r15_diff;
    }
    if(w&(1u<<21))arm.reg[rn]=wb;
    return 1;
}
