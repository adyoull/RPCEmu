/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native trial: translate guest basic blocks to A32 and run them back to
 * back. Included by arm.c. Classic GCCSDK 4.7.4 builds this; the emitted
 * code uses no VFP or NEON.
 *
 * What a block may assume
 * - It covers one straight run of instructions inside one 4 KiB guest page.
 * - Guest register changes go to arm.reg at once, so every exit is exact.
 * - Any access that is not aligned and directly mapped leaves the block
 *   before the instruction. The interpreter then performs it.
 * - No device, exception, mode change or mapping change happens inside.
 * - A block runs only if all of it fits the caller's slot budget.
 *
 * Changed guest code
 * - A RAM page holding translated code never has a direct write mapping.
 *   Writes to it reach mem_phys_write32/8, which call tr_written().
 *   This holds for every virtual alias, HostFS and DMA alike.
 * - Links join blocks of one page only, so dropping a page is enough.
 * - Entries used across pages are dropped when any mapping changes.
 *
 * Host registers: r4 guest registers, r5 read map, r6 write map, r7 slots
 * left, r8 guest NZCV, r9 mode tag, r0-r3 cached guest registers, ip and
 * lr scratch. r10 (sl) and r11 (fp) are never touched. */
enum { TR_WORDS=0x80000, TR_BLOCKS=16384, TR_HASH=8192, TR_JUMPS=2048,
       TR_LEN=32, TR_ROOM=1200, TR_HOT=6, TR_RAM=65536, TR_SLOTS=2048 };
unsigned tr_pages;              /* RAM pages that hold translated code */
unsigned tr_blocks,tr_flushes,tr_dropped,tr_words,tr_entries;
int tr_enabled=1;               /* the older native tests clear this */
#ifdef __riscos__
typedef struct {
    const uint32_t *src;
    uint32_t pc;
    uint32_t *entry;
    uint16_t next,page_next;
    uint8_t count,kind;
} TrBlock;
/* On pages of its own: an emulated host is slow to write beside code. */
static uint32_t tr_code[TR_WORDS] __attribute__((aligned(4096)));
static TrBlock tr_block[TR_BLOCKS];
static uint16_t tr_hash[TR_HASH];
static uint8_t tr_heat[TR_HASH];
static uint32_t tr_jump[TR_JUMPS*2];
static uint16_t tr_first[TR_RAM];       /* blocks of a RAM page */
static uint16_t tr_slot[TR_RAM];        /* which bitmap describes it */
static uint8_t tr_mapped[TR_RAM];       /* may have direct write mappings */
static uint32_t tr_used[TR_SLOTS][32];  /* translated words of a page */
static uint16_t tr_free[TR_SLOTS];
static unsigned tr_nfree,tr_next,tr_nblock,tr_jumps_live,tr_generation;
static struct { uint32_t tag; const uint32_t *base; } tr_fetch[64];
static struct {
    uint32_t *regs;uintptr_t *read,*write;uint32_t left,flags,tag;
    uint32_t pc,*link,out_left,out_flags;
} tr_io;
static uint32_t *tr_exit,*tr_stop,*tr_far;
static int tr_reason;

/* One aligned data word in an otherwise protected code page. Indexed by
 * the runtime r9 tag (privilege plus PC width). A page-wide write mapping
 * must remain absent even when this narrow exception is available. */
static uint32_t tr_word_addr[4];
static uintptr_t tr_word_base[4];
static void tr_forget_word(void){
    memset(tr_word_addr,0xff,sizeof tr_word_addr);
}

/* ---- page tracking ---------------------------------------------------- */
static unsigned tr_page_id(uintptr_t host){
    uintptr_t off=host-(uintptr_t)ram00;
    if(off<2*((uintptr_t)mem_rammask+1))return off>>12;
    off=host-(uintptr_t)ram1;
    if(ram1 && off<0x8000000u)return 32768+(off>>12);
    return TR_RAM;
}
void tr_map_changed(void){
    tr_forget_word();
    if(!tr_jumps_live)return;
    memset(tr_jump,0xff,sizeof tr_jump);
    memset(tr_fetch,0xff,sizeof tr_fetch);
    tr_jumps_live=0;
}
static void tr_flush(void){
    unsigned i;
    memset(tr_hash,0,sizeof tr_hash);
    memset(tr_heat,0,sizeof tr_heat);
    memset(tr_first,0,sizeof tr_first);
    memset(tr_slot,0,sizeof tr_slot);
    for(i=1;i<TR_SLOTS;i++)tr_free[i-1]=(uint16_t)i;
    tr_nfree=TR_SLOTS-1;
    tr_next=0;tr_nblock=1;tr_pages=0;tr_exit=NULL;
    tr_jumps_live=1;tr_map_changed();
    tr_generation++;tr_flushes++;
}
/* Guest memory was replaced as a whole: reset, or a private test ROM. */
void tr_reset(void){
    tr_flush();
    memset(tr_mapped,1,sizeof tr_mapped);
}
static void tr_drop_page(unsigned id){
    unsigned i;
    for(i=tr_first[id];i;i=tr_block[i].page_next){
        TrBlock *b=tr_block+i;
        uint16_t *p=tr_hash+(((uintptr_t)b->src>>2)&(TR_HASH-1));
        while(*p && *p!=i)p=&tr_block[*p].next;
        if(*p)*p=b->next;
    }
    tr_first[id]=0;
    tr_free[tr_nfree++]=tr_slot[id];tr_slot[id]=0;
    tr_pages--;tr_dropped++;
    tr_jumps_live=1;tr_map_changed();
}
/* After any slow write to guest RAM. The store itself never came from a
 * translated block, so no native frame can be running stale code. */
void tr_written(const void *host){
    unsigned id=tr_page_id((uintptr_t)host),slot,word;
    if(id>=TR_RAM || !(slot=tr_slot[id]))return;
    word=(((uintptr_t)host-(uintptr_t)(id<32768?ram00:ram1))>>2)&1023;
    if(tr_used[slot][word>>5]&(1u<<(word&31)))tr_drop_page(id);
}
/* May this page be given a direct write mapping? */
int tr_may_map(uintptr_t host,uint32_t addr,uint8_t perm){
    unsigned id=tr_page_id(host);
    if(id>=TR_RAM)return 1;
    if(tr_slot[id]){
        unsigned word=(addr>>2)&1023;
        /* Called after translation and write permission checks. Exclude
         * DRAM scanout, where stores also have dirty-page side effects. */
        if(mem_vrammask && !(addr&3) &&
           !(tr_used[tr_slot[id]][word>>5]&(1u<<(word&31)))){
            unsigned tag;
            for(tag=0;tag<4;tag++){
                unsigned bit=(tag&1)?TLB_PERM_PRIV_W:TLB_PERM_USER_W;
                tr_word_addr[tag]=(perm&bit)?addr:0xffffffffu;
                tr_word_base[tag]=host-(addr&~4095u);
            }
        }
        return 0;
    }
    tr_mapped[id]=1;
    return 1;
}
/* First code in a RAM page: remove direct write mappings at every
 * virtual address and both privilege levels. */
static int tr_claim_page(unsigned id,uintptr_t host){
    int m,c;
    if(tr_slot[id])return 1;
    if(!tr_nfree)return 0;
    if(tr_mapped[id]){
        for(m=0;m<2;m++){
            uintptr_t *map=mem_write_map(m);
            for(c=0;c<vaddr_used;c++){
                uint32_t page=vwaddrls[m][c];
                if(page==0xffffffffu || map[page]==0xffffffffu)continue;
                if(((map[page]&~(uintptr_t)3)+((uintptr_t)page<<12))==host)
                    map[page]=0xffffffffu;
            }
        }
        tr_mapped[id]=0;
    }
    tr_slot[id]=tr_free[--tr_nfree];
    memset(tr_used[tr_slot[id]],0,sizeof tr_used[0]);
    tr_pages++;
    return 1;
}

/* ---- emitter ---------------------------------------------------------- */
enum { LIT_VALUE, LIT_LINK, LIT_LINK_ADDRESS };
static struct {
    uint32_t *out;
    unsigned n;
    uint8_t guest[4],age[4];
    unsigned clock;
    int in_host,in_r8;          /* where the current guest NZCV lives */
    unsigned nlit,nstub,nlink;
    struct { uint32_t value;uint16_t at;uint8_t kind,reg; } lit[TR_LEN*8];
    struct { uint16_t at;uint8_t cond,index; } stub[TR_LEN*4];
    struct { uint32_t pc;uint16_t lit; } link[4];
} E;
/* A function, so that its argument may use E.n: older compilers order a
 * macro version differently. */
static void W(uint32_t word){E.out[E.n]=word;E.n++;}
static uint32_t tr_branch(unsigned cond,const uint32_t *at,const uint32_t *to){
    return (cond<<28)|0x0a000000u|(((uint32_t)(to-at)-2)&0xffffffu);
}
/* ldr<cond> reg,[pc,#literal]; reg 15 jumps through it. */
static unsigned tr_literal(unsigned cond,unsigned reg,uint32_t value,unsigned kind){
    E.lit[E.nlit].value=value;E.lit[E.nlit].kind=(uint8_t)kind;
    E.lit[E.nlit].at=(uint16_t)E.n;
    W((cond<<28)|0x059f0000u|(reg<<12));
    return E.nlit++;
}
static void need_host(void){
    if(!E.in_host){W(0xe128f008u);E.in_host=1;} /* msr cpsr_f,r8 */
}
static void need_r8(void){
    if(!E.in_r8){W(0xe10f8000u);E.in_r8=1;}     /* mrs r8,cpsr */
}
static void forget(void){memset(E.guest,0xff,sizeof E.guest);}
static int find(unsigned g){
    int h;
    for(h=0;h<4;h++)if(E.guest[h]==g)return h;
    return -1;
}
/* pins: host registers this instruction already relies on */
static int tr_pick(unsigned pins){
    int h,best=-1;
    for(h=0;h<4;h++){
        if(pins&(1u<<h))continue;
        if(E.guest[h]==0xff)return h;
        if(best<0 || (uint8_t)(E.clock-E.age[h])>(uint8_t)(E.clock-E.age[best]))best=h;
    }
    return best;
}
static int use(unsigned g,unsigned *pins){
    int h=find(g);
    if(h<0){
        h=tr_pick(*pins);
        E.guest[h]=(uint8_t)g;
        W(0xe5940000u|((unsigned)h<<12)|(g*4));
    }
    E.age[h]=(uint8_t)++E.clock;*pins|=1u<<h;
    return h;
}
static int def(unsigned g,unsigned *pins){
    int h=find(g);
    if(h<0){h=tr_pick(*pins);E.guest[h]=(uint8_t)g;}
    E.age[h]=(uint8_t)++E.clock;*pins|=1u<<h;
    return h;
}
static void keep(unsigned g,unsigned h){W(0xe5840000u|(h<<12)|(g*4));}
/* Leave for the interpreter at instruction i if cond holds. */
static void guard(unsigned cond,unsigned i){
    E.stub[E.nstub].at=(uint16_t)E.n;
    E.stub[E.nstub].cond=(uint8_t)cond;
    E.stub[E.nstub++].index=(uint8_t)i;
    W(0);
}
/* ip = virtual address on entry. lr = map entry, checked, on return. */
static void tr_check(unsigned addr,int store,unsigned align,unsigned i){
    need_r8();
    W(0xe1a0e620u|addr);                        /* mov lr,addr,lsr #12 */
    W(store?0xe796e10eu:0xe795e10eu);           /* ldr lr,[map,lr,lsl #2] */
    W(store?0xe31e0003u:0xe31e0001u);           /* tst lr,#tag */
    if(align)W(0x03100000u|(addr<<16)|align);   /* tsteq addr,#align */
    E.in_host=0;
    guard(1,i);
}
/* STR only. Keep ordinary aligned stores on the direct map. On a miss,
 * require an exact virtual address and the current privilege tag. The
 * invalid tag is unaligned, so it can never pass both checks. */
static void tr_check_word_store(unsigned addr,unsigned i){
    unsigned hit;
    need_r8();
    W(0xe1a0e620u|addr);                        /* mov lr,addr,lsr #12 */
    W(0xe796e10eu);                             /* ldr lr,[r6,lr,lsl #2] */
    W(0xe31e0003u);                             /* tst lr,#3 */
    W(0x03100003u|(addr<<16));                  /* tsteq addr,#3 */
    E.in_host=0;
    hit=E.n;W(0);
    W(0xe3100003u|(addr<<16));                  /* tst addr,#3 */
    guard(1,i);
    tr_literal(14,14,(uint32_t)(uintptr_t)tr_word_addr,LIT_VALUE);
    W(0xe79ee109u);                             /* ldr lr,[lr,r9,lsl #2] */
    W(0xe15e0000u|addr);                        /* cmp lr,addr */
    guard(1,i);
    tr_literal(14,14,(uint32_t)(uintptr_t)tr_word_base,LIT_VALUE);
    W(0xe79ee109u);
    E.out[hit]=tr_branch(0,E.out+hit,E.out+E.n);
}
/* add/sub rd,rn,#0..4095 without touching the flags; returns rd or rn */
static unsigned tr_offset(unsigned rd,unsigned rn,uint32_t imm,int up){
    uint32_t op=up?0xe2800000u:0xe2400000u;
    if(!imm)return rn;
    if(imm&255){W(op|(rn<<16)|(rd<<12)|(imm&255));rn=rd;}
    if(imm>>8)W(op|(rn<<16)|(rd<<12)|0xc00u|(imm>>8));
    return rd;
}
/* Jump to a fixed guest address. Within the page a private literal holds
 * the target, so linking never changes code. Needs NZCV in r8. */
static void tr_goto(unsigned cond,uint32_t from,uint32_t to){
    if((from>>12)==(to>>12)){
        E.link[E.nlink].pc=to;
        E.link[E.nlink++].lit=(uint16_t)tr_literal(cond,15,0,LIT_LINK);
    }else{
        tr_literal(cond,0,to,LIT_VALUE);
        W(tr_branch(cond,E.out+E.n,tr_far));
    }
}
/* r0 = raw guest target. Look it up here, for its own branch history. */
static void tr_jump_r0(int code32){
    W(code32?0xe3c00003u:0xe3c003ffu);          /* bic r0,r0,#PSR and low bits */
    W(0xe1801009u);                             /* orr r1,r0,r9 */
    W(0xe1a0c980u);                             /* mov ip,r0,lsl #19 */
    tr_literal(14,14,(uint32_t)(uintptr_t)tr_jump,LIT_VALUE);
    W(0xe08ec92cu);                             /* add ip,lr,ip,lsr #18 */
    W(0xe89c000cu);                             /* ldmia ip,{r2,r3} */
    W(0xe1520001u);                             /* cmp r2,r1 */
    W(0x01a0f003u);                             /* moveq pc,r3 */
    W(0xe3a01001u);                             /* mov r1,#1 */
    W(tr_branch(14,E.out+E.n,tr_exit));
}
static void tr_literals(uint32_t *out,unsigned n){
    unsigned i;
    for(i=0;i<E.nlit;i++){
        unsigned at=E.lit[i].at;
        if(n+i-at-2>1023)fatal("translator: literal out of range");
        out[at]=(out[at]&~0xfffu)|((n+i-at-2)*4);
    }
}
static void tr_runtime(void){
    uint32_t *out=tr_code;
    unsigned i,n;
    E.out=out;E.n=0;E.nlit=0;
    W(0xe92d53f0u);                             /* push {r4-r9,ip,lr} */
    tr_literal(14,12,(uint32_t)(uintptr_t)&tr_io,LIT_VALUE);
    W(0xe89c03f0u);                             /* ldmia ip,{r4-r9} */
    W(0xe1a0f000u);                             /* mov pc,r0 */
    tr_stop=out+E.n;
    W(0xe3a01000u);                             /* mov r1,#0 */
    tr_exit=out+E.n;
    tr_literal(14,12,(uint32_t)(uintptr_t)&tr_io.pc,LIT_VALUE);
    W(0xe88c0183u);                             /* stmia ip,{r0,r1,r7,r8} */
    W(0xe8bd93f0u);                             /* pop {r4-r9,ip,pc} */
    tr_far=out+E.n;
    tr_jump_r0(1);
    tr_literals(out,E.n);
    n=E.n;
    for(i=0;i<E.nlit;i++)out[n++]=E.lit[i].value;
    if(_swix(OS_SynchroniseCodeAreas,_INR(0,2),1,out,out+n-1))
        fatal("translator: cannot synchronise code");
    tr_next=n;
}

/* ---- one instruction -------------------------------------------------- */
enum { TR_NO, TR_OK, TR_END };
static uint32_t tr_dp(uint32_t w,unsigned cond,int d,int n,int m,int s){
    uint32_t x=(cond<<28)|(w&0x03f00000u);
    if(n>=0)x|=(uint32_t)n<<16;
    if(d>=0)x|=(uint32_t)d<<12;
    if(w&(1u<<25))return x|(w&0xfff);
    x|=(uint32_t)m;
    return s>=0?x|(w&0x70)|((uint32_t)s<<8):x|(w&0xfe0);
}
/* Skip round a conditional access. Both paths must agree afterwards. */
static uint8_t tr_snap[4];
static unsigned tr_skip(unsigned cond){
    unsigned at=E.n;
    need_host();need_r8();
    at=E.n;W((cond^1)<<28);
    memcpy(tr_snap,E.guest,4);
    return at;
}
static void tr_join(unsigned at,unsigned changed){
    int h;
    need_r8();
    E.out[at]|=tr_branch(0,E.out+at,E.out+E.n)&0x0fffffffu;
    for(h=0;h<4;h++)
        if(E.guest[h]!=tr_snap[h] || (E.guest[h]<16 && (changed>>E.guest[h])&1))E.guest[h]=0xff;
    E.in_host=0;
}
static int tr_multiple(uint32_t w,uint32_t pc,unsigned i,int code32){
    unsigned cond=w>>28,rn=(w>>16)&15,mask=w&0xffff,load=(w>>20)&1,wb=(w>>21)&1,up=(w>>23)&1;
    unsigned bytes=arm_ldm_stm_offset(mask),pins=0,at=0,h,t,rest=mask&0x7fff;
    if((w&(1u<<22)) || rn==15 || !mask || (!load && (mask&0x8000)) || (wb && (mask&(1u<<rn))))return TR_NO;
    h=(unsigned)use(rn,&pins);
    if(cond!=14)at=tr_skip(cond);
    {
        int first=up?((w>>24)&1)*4:-(int)bytes+(((w>>24)&1)?0:4);
        unsigned a=tr_offset(12,h,(uint32_t)(first<0?-first:first),first>=0);
        if(a!=12)W(0xe1a0c000u|a);              /* mov ip,base */
    }
    tr_check(12,!load,3,i);
    if(bytes>4){
        t=(h+1)&3;E.guest[t]=0xff;
        W(0xe1a00a0cu|(t<<12));                 /* mov t,ip,lsl #20 */
        /* cmn t,#(bytes-4)<<20: carry if the last word is on another page */
        W(0xe3700600u|(t<<16)|(bytes-4));
        guard(2,i);
    }
    W(0xe08ee00cu);                             /* add lr,lr,ip */
    if(wb){
        W((up?0xe2800000u:0xe2400000u)|(h<<16)|(h<<12)|bytes);
        keep(rn,h);
    }
    forget();
    while(rest){
        unsigned reg[4],k=0,j;
        do{reg[k++]=(unsigned)__builtin_ctz(rest);rest&=rest-1;}while(k<4 && rest);
        if(load)W(0xe8be0000u|((1u<<k)-1));     /* ldmia lr!,{r0..} */
        if(k>1 && reg[k-1]-reg[0]==k-1){
            unsigned base=4;
            if(reg[0]){W(0xe284c000u|(reg[0]*4));base=12;}
            W((load?0xe8800000u:0xe8900000u)|(base<<16)|((1u<<k)-1));
        }else for(j=0;j<k;j++)
            W((load?0xe5840000u:0xe5940000u)|(j<<12)|(reg[j]*4));
        if(!load)W(0xe8ae0000u|((1u<<k)-1));    /* stmia lr!,{r0..} */
        forget();
        for(j=0;j<k;j++){E.guest[j]=(uint8_t)reg[j];E.age[j]=(uint8_t)++E.clock;}
    }
    if(mask&0x8000){
        W(0xe59e0000u);                         /* ldr r0,[lr] */
        forget();
        tr_jump_r0(code32);
        if(cond!=14){tr_join(at,0xffff);tr_goto(14,pc,(pc+4)&arm.r15_mask);}
        return TR_END;
    }
    if(cond!=14)tr_join(at,0xffff);
    return TR_OK;
}
/* kind: 0 word, 1 byte, 2 halfword, 3 signed byte, 4 signed halfword */
static int tr_single(uint32_t w,uint32_t pc,unsigned i,int code32,unsigned kind){
    unsigned cond=w>>28,rn=(w>>16)&15,rd=(w>>12)&15,rm=w&15,load=(w>>20)&1;
    unsigned pre=(w>>24)&1,up=(w>>23)&1,wb=!pre || ((w>>21)&1);
    unsigned reg,pins=0,at=0,a,n=0,m=0,d=0,align=kind==0?3:kind==2||kind==4?1:0;
    uint32_t imm;
    if(kind<2){reg=(w>>25)&1;imm=w&0xfff;if(reg && !shifted_rm(w))return TR_NO;}
    else{reg=!((w>>22)&1);imm=((w>>4)&0xf0)|(w&15);if(reg && rm==15)return TR_NO;}
    if(!pre && ((w>>21)&1))return TR_NO;
    if(rd==15 && (!load || kind))return TR_NO;
    if(rn==15 && (wb || kind>1 || (reg && !load)))return TR_NO;
    if(wb && rn==rd)return TR_NO;
    if(load && !pre && reg && rd==rm)return TR_NO;
    if(rn==15){
        uint32_t to=up?pc+8+imm:pc+8-imm;
        if(reg)m=(unsigned)use(rm,&pins);
        if(!load)d=(unsigned)use(rd,&pins);
        if(cond!=14)at=tr_skip(cond);
        if(reg)to=pc+8;
        tr_literal(14,12,to,LIT_VALUE);a=12;
        if(reg)W((up?0xe08cc000u:0xe04cc000u)|(w&0xfe0)|m);
    }else{
        n=(unsigned)use(rn,&pins);
        if(reg)m=(unsigned)use(rm,&pins);
        if(!load)d=(unsigned)use(rd,&pins);
        if(cond!=14)at=tr_skip(cond);
        a=n;
        if(pre){
            if(reg){
                W((up?0xe0800000u:0xe0400000u)|(n<<16)|(12u<<12)|(kind<2?w&0xfe0:0)|m);
                a=12;
            }else a=tr_offset(12,n,imm,up);
        }
    }
    if(!load && !kind)tr_check_word_store(a,i);
    else tr_check(a,!load,align,i);
    if(load){
        static const uint32_t op[]={0xe7900000u,0xe7d00000u,0xe19000b0u,0xe19000d0u,0xe19000f0u};
        d=rd==15?12:(unsigned)def(rd,&pins);
        if(rd==15){
            /* keep the address for writeback; the value goes through r0 last */
            W(0xe79ec000u|a|(12u<<12));
            if(wb && a==12){
                /* pre-indexed: recompute, the address register is gone */
                if(reg)W((up?0xe0800000u:0xe0400000u)|(n<<16)|(n<<12)|(w&0xfe0)|m);
                else tr_offset(n,n,imm,up);
                keep(rn,n);wb=0;
            }
        }else{
            W(op[kind]|(14u<<16)|(d<<12)|a);
            keep(rd,d);
        }
    }else{
        static const uint32_t op[]={0xe7800000u,0xe7c00000u,0xe18000b0u};
        W(op[kind]|(14u<<16)|(d<<12)|a);
    }
    if(wb && rn!=15){
        if(pre){if(a==12)W(0xe1a0000cu|(n<<12));}
        else if(reg)W((up?0xe0800000u:0xe0400000u)|(n<<16)|(n<<12)|(kind<2?w&0xfe0:0)|m);
        else tr_offset(n,n,imm,up);
        keep(rn,n);
    }
    if(rd==15){
        W(0xe1a0000cu);                         /* mov r0,ip */
        forget();
        tr_jump_r0(code32);
        if(cond!=14){tr_join(at,0xffff);tr_goto(14,pc,(pc+4)&arm.r15_mask);}
        return TR_END;
    }
    if(cond!=14)tr_join(at,(load?1u<<rd:0)|(wb?1u<<rn:0));
    return TR_OK;
}
/* ip = a return address, with the PSR in it for 26-bit code. */
static void tr_link_value(uint32_t value,int code32){
    tr_literal(14,12,value,LIT_VALUE);
    if(!code32){
        W(0xe594e03cu);                         /* ldr lr,[r4,#60] */
        W(0xe20ee3c3u);                         /* and lr,lr,#I,F,mode */
        W(0xe18cc00eu);                         /* orr ip,ip,lr */
        W(0xe208e20fu);                         /* and lr,r8,#NZCV */
        W(0xe18cc00eu);
    }
}
static int tr_multiply(uint32_t w){
    unsigned cond=w>>28,rh=(w>>16)&15,rl=(w>>12)&15,rs=(w>>8)&15,rm=w&15,pins=0;
    unsigned acc=(w>>21)&1,flags=(w>>20)&1;
    int s,m,l,h;
    if(rs==15 || rm==15 || rh==15)return TR_NO;
    if((w&0x0fc000f0u)==0x90u){
        if(rh==rm || (acc && rl==15))return TR_NO;
        m=use(rm,&pins);s=use(rs,&pins);l=acc?use(rl,&pins):0;
        h=cond!=14?use(rh,&pins):def(rh,&pins);
        if(cond!=14 || flags)need_host();
        W((cond<<28)|(w&0x00300000u)|0x90u|((uint32_t)h<<16)|((uint32_t)l<<12)|((uint32_t)s<<8)|(uint32_t)m);
        keep(rh,(unsigned)h);
    }else{
        if(!arm.arch_v4 || rl==15 || rl==rh || rl==rm || rh==rm)return TR_NO;
        m=use(rm,&pins);s=use(rs,&pins);
        if(cond!=14 || acc){l=use(rl,&pins);h=use(rh,&pins);}
        else{l=def(rl,&pins);h=def(rh,&pins);}
        if(cond!=14 || flags)need_host();
        W((cond<<28)|(w&0x00f00000u)|0x90u|((uint32_t)h<<16)|((uint32_t)l<<12)|((uint32_t)s<<8)|(uint32_t)m);
        keep(rl,(unsigned)l);keep(rh,(unsigned)h);
    }
    if(flags)E.in_r8=0;
    return TR_OK;
}
static int tr_alu(uint32_t w,uint32_t pc,int code32){
    unsigned cond=w>>28,op=(w>>20)&31,rn=(w>>16)&15,rd=(w>>12)&15,pins=0;
    int flags=op&1,compare=op>=16 && op<24,unary=(op&~1u)==26 || (op&~1u)==30;
    int n=-1,m=-1,s=-1,d=-1,at=-1;
    if(!alu_op(op) || (compare && !flags))return TR_NO;
    if(rd==15 && (compare || flags))return TR_NO;
    if((w&0x0fff0fffu)==0x01a0000fu && rd!=15){
        /* MOV Rd,PC, usually the link for a computed call. */
        if(cond!=14)return TR_NO;
        need_r8();
        tr_link_value(pc+8,code32);
        d=def(rd,&pins);
        W(0xe1a0000cu|((uint32_t)d<<12));keep(rd,(unsigned)d);
        return TR_OK;
    }
    if(!(w&(1u<<25))){
        if((w&15)==15)return TR_NO;
        if(w&16){if(!alu_rm(w))return TR_NO;s=(w>>8)&15;}
    }
    if(!unary && rn!=15)n=use(rn,&pins);
    if(!(w&(1u<<25))){m=use(w&15,&pins);if(s>=0)s=use((unsigned)s,&pins);}
    if(!unary && rn==15){tr_literal(14,14,pc+8,LIT_VALUE);n=14;}
    if(rd==15){
        /* A computed jump. The result goes to the lookup in r0. */
        if(cond!=14 || op==10 || op==12 || op==14 || (m>=0 && s<0 && (w&0xff0)==0x60))need_host();
        need_r8();
        if(cond!=14)at=(int)tr_skip(cond);
        W(tr_dp(w,14,0,n,m,s));
        forget();
        tr_jump_r0(code32);
        if(at>=0){tr_join((unsigned)at,0xffff);tr_goto(14,pc,(pc+4)&arm.r15_mask);}
        return TR_END;
    }
    if(!compare)d=cond!=14?use(rd,&pins):def(rd,&pins);
    /* Carry in, a predicate, or a flag this operation leaves alone. */
    if(cond!=14 || (op>=10 && op<=15) || (m>=0 && s<0 && (w&0xff0)==0x60) ||
       (flags && logical_flags(op)))need_host();
    W(tr_dp(w,cond,d,n,m,s));
    if(d>=0)keep(rd,(unsigned)d);
    if(flags){E.in_r8=0;E.in_host=1;}
    return TR_OK;
}
/* MRS and MSR for 32-bit modes. Interrupt masks may change here, since a
 * block never starts with an event pending and none can arrive inside it.
 * A new mode, User mode and System mode go to the interpreter. */
static int tr_status(uint32_t w,unsigned i,int code32){
    const unsigned spsr=(unsigned)offsetof(ARMState,spsr),mode=(unsigned)offsetof(ARMState,mode);
    unsigned saved=(w>>22)&1,rd=(w>>12)&15,pins=0,v=0,write=(w>>21)&1;
    if(!code32 || (w>>28)!=14)return TR_NO;
    if(!write){
        if((w&0x0fbf0fffu)!=0x010f0000u || rd==15)return TR_NO;
        need_r8();
        if(!saved){
            W(0xe594c040u);                     /* ldr ip,[r4,#64] */
            W(0xe3ccc20fu);                     /* bic ip,ip,#NZCV */
            W(0xe208e20fu);                     /* and lr,r8,#NZCV */
            v=(unsigned)def(rd,&pins);
            W(0xe18c000eu|(v<<12));             /* orr v,ip,lr */
            keep(rd,v);
            return TR_OK;
        }
    }else{
        if((w&0x0fb0f000u)==0x0320f000u){
            v=(unsigned)tr_pick(0);E.guest[v]=0xff;pins=1u<<v;
            tr_literal(14,v,arm_imm(w),LIT_VALUE);
        }else if((w&0x0fb0fff0u)==0x0120f000u && (w&15)!=15)v=(unsigned)use(w&15,&pins);
        else return TR_NO;
        need_r8();
    }
    if(saved || (w&(1u<<16))){
        W(0xe3190001u);                         /* tst r9,#1 */
        E.in_host=0;guard(0,i);
    }
    if(!saved){
        if(w&(1u<<16)){
            W(0xe594c040u);
            W(0xe02ce000u|v);                   /* eor lr,ip,v */
            W(0xe31e001fu);guard(1,i);          /* tst lr,#mode */
            W(0xe3ccc0c0u);                     /* bic ip,ip,#I and F */
            W(0xe200e0c0u|(v<<16));             /* and lr,v,#I and F */
            W(0xe18cc00eu);
            W(0xe584c040u);
        }
        if(w&(1u<<19)){W(0xe1a08000u|v);E.in_host=0;} /* mov r8,v */
        return TR_OK;
    }
    W(0xe5940000u|(12u<<12)|mode);
    W(0xe20ce00fu);                             /* and lr,ip,#15 */
    W(0xe35e000fu);guard(0,i);                  /* cmp lr,#15 */
    W(0xe084e10eu);                             /* add lr,r4,lr,lsl #2 */
    if(!write){
        v=(unsigned)def(rd,&pins);
        W(0xe59e0000u|(v<<12)|spsr);keep(rd,v);
        return TR_OK;
    }
    W(0xe59ec000u|spsr);
    if(w&(1u<<16)){
        unsigned t=(unsigned)tr_pick(pins);E.guest[t]=0xff;
        W(0xe3ccc0dfu);W(0xe20000dfu|(v<<16)|(t<<12));W(0xe18cc000u|t);
    }
    if(w&(1u<<19)){
        unsigned t=(unsigned)tr_pick(pins);E.guest[t]=0xff;
        W(0xe3ccc20fu);W(0xe200020fu|(v<<16)|(t<<12));W(0xe18cc000u|t);
    }
    W(0xe58ec000u|spsr);
    return TR_OK;
}
/* Copy, fill and timer loops, and a branch to itself, have better bulk
 * handling in the interpreter's branch case. Leave their back edge there. */
static int tr_bulk_loop(const uint32_t *at,uint32_t pc,uint32_t w){
    const uint32_t *t=at-3;
    if((w&0x00ffffffu)==0xfffffeu)return 1;
    if((w&0x00ffffffu)!=0xfffffbu || (pc&4095)<12)return 0;
    if((w>>28)==0)return (t[0]&0xfff00fffu)==0xe5c0004cu;
    if((w>>28)==2)return (t[0]&0xfff00000u)==0x28a00000u;
    return (w>>28)==1 && (t[0]&0xfff00000u)==0xe8b00000u &&
           (t[1]&0xfff00000u)==0xe8a00000u && (t[2]&0xfff00f00u)==0xe2500000u &&
           (t[0]&65535)==(t[1]&65535);
}
static int tr_insn(const uint32_t *at,uint32_t w,uint32_t pc,unsigned i,int code32){
    unsigned cond=w>>28;
    if(cond==15)return TR_NO;
    switch((w>>25)&7){
    case 0:
        if((w&0x90)==0x90){
            if((w&0x0f0000f0u)==0x90u)return (w&0x00c00000u)==0x00400000u?TR_NO:tr_multiply(w);
            if(!arm.arch_v4 || (w&0x60)==0)return TR_NO;
            if((w&0xf0)==0xb0)return tr_single(w,pc,i,code32,2);
            if(!(w&(1u<<20)))return TR_NO;
            return tr_single(w,pc,i,code32,(w&0x20)?4:3);
        }
        if((w&0x01900000u)==0x01000000u)return tr_status(w,i,code32);
        return tr_alu(w,pc,code32);
    case 1:
        if((w&0x01900000u)==0x01000000u)return tr_status(w,i,code32);
        return tr_alu(w,pc,code32);
    case 3:if(w&16)return TR_NO; /* fall through */
    case 2:return tr_single(w,pc,i,code32,(w>>22)&1);
    case 4:return tr_multiple(w,pc,i,code32);
    case 5:{
        uint32_t to=(pc+8+(uint32_t)((int32_t)(w<<8)>>6))&arm.r15_mask;
        if(w&(1u<<24)){
            unsigned skip=0;
            if(cond!=14)skip=tr_skip(cond);
            need_r8();
            tr_link_value(pc+4,code32);
            keep(14,12);
            tr_goto(14,pc,to);
            if(cond!=14){tr_join(skip,0xffff);tr_goto(14,pc,(pc+4)&arm.r15_mask);}
            return TR_END;
        }
        if(tr_bulk_loop(at,pc,w))return TR_NO;
        need_r8();
        if(cond!=14)need_host();
        tr_goto(cond,pc,to);
        if(cond!=14)tr_goto(14,pc,(pc+4)&arm.r15_mask);
        return TR_END;
    }
    }
    return TR_NO;
}

/* ---- blocks ----------------------------------------------------------- */
static __attribute__((noinline)) TrBlock *tr_translate(const uint32_t *src,uint32_t pc,int code32){
    unsigned n,i,limit=1024-((pc>>2)&1023),count,first,id,entry_at;
    int state=TR_OK;
    uint32_t *out;
    TrBlock *b;
    id=tr_page_id((uintptr_t)src);
    if(id>=TR_RAM && ((uintptr_t)src<(uintptr_t)rom || (uintptr_t)src>=(uintptr_t)rom+ROMSIZE))return NULL;
    if(!tr_exit || tr_next+TR_ROOM>TR_WORDS || tr_nblock>=TR_BLOCKS || (id<TR_RAM && !tr_nfree)){
        tr_flush();tr_runtime();
    }
    if(limit>TR_LEN)limit=TR_LEN;
    out=E.out=tr_code+tr_next;E.n=0;E.nlit=E.nstub=E.nlink=0;E.clock=0;
    forget();
    entry_at=E.n;W(0);guard(11,0);              /* subs r7,r7,#count; blt */
    E.in_host=0;E.in_r8=1;
    for(n=0;n<limit && E.n<600;n++){
        unsigned was=E.n;
        state=tr_insn(src+n,src[n],pc+4*n,n,code32);
        if(state==TR_NO){
            /* A rejected instruction emits nothing. */
            if(E.n!=was)fatal("translator: partial instruction %08x",src[n]);
            break;
        }
        if(state==TR_END){n++;break;}
    }
    count=n;
    b=tr_block+tr_nblock;
    b->src=src;b->pc=pc;b->kind=(uint8_t)code32;b->count=(uint8_t)count;
    b->entry=NULL;
    if(count>1 || (count && state==TR_END)){
        if(state!=TR_END){
            need_r8();
            if(state==TR_NO){
                tr_literal(14,0,pc+4*n,LIT_VALUE);
                W(tr_branch(14,out+E.n,tr_stop));
            }else tr_goto(14,pc,(pc+4*n)&arm.r15_mask);
        }
        out[entry_at]=0xe2577000u|count;
        for(i=0;i<E.nstub;){
            unsigned index=E.stub[i].index,j=i;
            /* Guards of one instruction share a stub. */
            for(;j<E.nstub && E.stub[j].index==index && (j==i || i);j++)
                out[E.stub[j].at]=tr_branch(E.stub[j].cond,out+E.stub[j].at,out+E.n);
            W(0xe2877000u|(count-index));
            tr_literal(14,0,pc+4*index,LIT_VALUE);
            if(!i){W(0xe3a01002u);W(tr_branch(14,out+E.n,tr_exit));} /* budget */
            else W(tr_branch(14,out+E.n,tr_stop));
            i=j;
        }
        for(i=0;i<E.nlink;i++){
            E.lit[E.link[i].lit].value=(uint32_t)(uintptr_t)(out+E.n);
            tr_literal(14,0,E.link[i].pc,LIT_VALUE);
            tr_literal(14,1,E.link[i].lit,LIT_LINK_ADDRESS);
            W(tr_branch(14,out+E.n,tr_exit));
        }
        first=E.n;
        tr_literals(out,first);
        for(i=0;i<E.nlit;i++){
            uint32_t v=E.lit[i].value;
            if(E.lit[i].kind==LIT_LINK_ADDRESS)v=(uint32_t)(uintptr_t)(out+first+v);
            W(v);
        }
        if(E.n>TR_ROOM)fatal("translator: block too long");
        if(_swix(OS_SynchroniseCodeAreas,_INR(0,2),1,out,out+E.n-1))return NULL;
        b->entry=out;
        tr_next+=E.n;tr_words+=E.n;tr_blocks++;native_compiles++;
    }
    if(id<TR_RAM){
        unsigned w0=(pc>>2)&1023,last=w0+(state==TR_NO && n<limit?n:n-1);
        uintptr_t page=(uintptr_t)src-(pc&4095);
        if(!tr_claim_page(id,page))return NULL;
        /* A newly translated instruction may cover the former data word
         * through a different virtual alias. Compare host addresses. */
        for(i=0;i<2;i++){
            uint32_t a=tr_word_addr[i];
            if(a!=0xffffffffu && tr_word_base[i]+a-(page+w0*4)<(last-w0+1)*4){
                tr_forget_word();break;
            }
        }
        for(i=w0;i<=last;i++)tr_used[tr_slot[id]][i>>5]|=1u<<(i&31);
        b->page_next=tr_first[id];tr_first[id]=(uint16_t)tr_nblock;
    }else b->page_next=0;
    i=((uintptr_t)src>>2)&(TR_HASH-1);
    b->next=tr_hash[i];tr_hash[i]=(uint16_t)tr_nblock++;
    return b;
}
static TrBlock *tr_find(const uint32_t *src,uint32_t pc,int code32){
    unsigned h=((uintptr_t)src>>2)&(TR_HASH-1),i;
    for(i=tr_hash[h];i;i=tr_block[i].next){
        TrBlock *b=tr_block+i;
        if(b->src==src && b->pc==pc && b->kind==code32)return b;
    }
    if(tr_heat[h]<TR_HOT){tr_heat[h]++;return NULL;}
    return tr_translate(src,pc,code32);
}
/* Run translated code from PC for at most budget slots. Returns the slots
 * used, with PC and flags as if each instruction had been interpreted. */
static __attribute__((noinline)) unsigned tr_run(unsigned budget){
    uint32_t pc=PC;
    unsigned left=budget;
    const int code32=cpsr==16;
    uint32_t tag=(memmode?1u:0)|(code32?2u:0),*link=NULL;
    tr_reason=1;
    for(;;){
        const uint32_t *base;
        TrBlock *b;
        unsigned generation,j;
        if((pc>>12)==pccache)base=pccache2;
        else{
            unsigned f=(pc>>12)&63;
            uint32_t key=(pc&~4095u)|tag;
            if(tr_fetch[f].tag==key)base=tr_fetch[f].base;
            else{
                base=getpccache(pc);
                if(!base)break;                 /* the interpreter raises it */
                tr_fetch[f].tag=key;tr_fetch[f].base=base;tr_jumps_live=1;
            }
            pccache=pc>>12;pccache2=base;
        }
        generation=tr_generation;
        b=tr_find(base+(pc>>2),pc,code32);
        if(!b || !b->entry){tr_reason=b?1:3;break;}
        if(link && generation==tr_generation)*link=(uint32_t)(uintptr_t)b->entry;
        if(b->count>left){tr_reason=2;break;}
        if(pc<0xfffff000u){
            j=((pc>>2)&(TR_JUMPS-1))*2;
            tr_jump[j]=pc|tag;tr_jump[j+1]=(uint32_t)(uintptr_t)b->entry;tr_jumps_live=1;
        }
        tr_io.regs=arm.reg;tr_io.read=vraddrl;tr_io.write=vwaddrl;
        tr_io.left=left;tr_io.flags=*pcpsr;tr_io.tag=tag;
        ((void (*)(uint32_t *))(uintptr_t)tr_code)(b->entry);
        tr_entries++;
        *pcpsr=(*pcpsr&0x0fffffffu)|(tr_io.out_flags&0xf0000000u);
        pc=tr_io.pc;left=tr_io.out_left;link=tr_io.link;
        if((uintptr_t)link<=2){
            if(link!=(uint32_t *)1){tr_reason=link?2:1;break;}
            link=NULL;
        }
        if(!left){tr_reason=2;break;}
    }
    if(left!=budget){
        native_slots+=budget-left;
        if(!code32)native26_slots+=budget-left;
        arm.reg[15]=((pc+8)&arm.r15_mask)|(arm.reg[15]&~arm.r15_mask);
    }
    return budget-left;
}
#else
void tr_map_changed(void){}
void tr_reset(void){}
void tr_written(const void *host){(void)host;}
int tr_may_map(uintptr_t host,uint32_t addr,uint8_t perm){
    (void)host;(void)addr;(void)perm;return 1;
}
#endif
