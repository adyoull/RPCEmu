/* SPDX-License-Identifier: GPL-2.0-or-later
 * Decoded A32 loop prefixes. Included by arm.c so both paths use the
 * same register file, conditions, flags and direct memory mappings. */
#ifdef RPCEMU_NO_DEBUGGER
enum { LOOP_LEN=64, LOOP_COUNT=1024 };
typedef struct {
    uint32_t word,imm;
    uint8_t op,cond,rn,rd;
} LoopOp;
typedef struct {
    const uint32_t *source;
    uintptr_t code_page;
    uint32_t words[LOOP_LEN];
    LoopOp ops[LOOP_LEN];
    unsigned count,seen,checked,branch,psr_index,always_loads,has_store,allow_store;
    int delta,stable;
} Loop;
static Loop loops[LOOP_COUNT];
extern int tr_enabled;
unsigned spin_slots,native26_slots,linked_slots,linked_calls;
unsigned native_loads,native_stores,native_copy_bytes,native_copy_slots;
int native_enabled;
/* Permit Rm with an immediate shift. Bit 4 selects a different
 * instruction class or a register-controlled shift. RRX depends on
 * carry, so it remains in the interpreter. */
static inline int shifted_rm(uint32_t word){
    return !(word&16) && (word&15)!=15 && (word&0xff0)!=0x60;
}
/* ARM data-processing operations use a six-bit subfield for
 * shift type, source and encoding class when Rs supplies the count.
 * Reject extra load/store, multiply and all PC operands. */
static inline int alu_rm(uint32_t w){
    if(!(w&16))return shifted_rm(w);
    return !(w&128) && (w&15)!=15 && ((w>>8)&15)!=15;
}
static inline int alu_op(unsigned op){
    return op<16 || (op>=17 && op<=23 && (op&1)) || (op>=24 && op<=31);
}
static inline int unary_op(unsigned op){
    return (op&~1u)==26 || (op&~1u)==30;
}
static inline int logical_flags(unsigned op){
    return (op&1) && (op<=3 || op==17 || op==19 || (op>=24 && op<=31));
}
static inline int direct_memory(uint32_t word){
    /* Immediate LDR/LDRB or STR/STRB, pre-index without writeback or ordinary post-index.
     * P=0 W=1 (unprivileged transfer) must go through the interpreter. */
    if((word&0x0c200000u)!=0x04000000u)return 0;
    if(word&(1u<<25))return native_enabled && shifted_rm(word);
    return (word&(1u<<20)) || native_enabled;
}
/* A tight device loop can revisit an unmapped STR millions of times.
 * Decline it before block lookup. Only inspect the current write map,
 * never fill it here. The emitter still checks every actual access. */
static inline int store_entry(uint32_t w,uint32_t pc,const uint32_t *src){
    unsigned rn=(w>>16)&15,rd=(w>>12)&15;
    if(!native_enabled || rn==15 || rd==15 || rn==rd || (w>>28)==15)return 0;
    uint32_t addr=arm.reg[rn];
    if(w&(1u<<24)){
        uint32_t offset=w&4095;
        addr=(w&(1u<<23))?addr+offset:addr-offset;
    }
    if(!(w&(1u<<22)) && (addr&3))return 0;
    uintptr_t base=vwaddrl[addr>>12];
    return !(base&3) && base+addr-((uintptr_t)src-(pc&4095))>=4096;
}
unsigned loop_branches,loop_rounds;
unsigned loop_hits,loop_slots,native_slots,native_compiles;
#ifdef __riscos__
#include "a32loop.h"
#endif
static unsigned decode_loop(Loop *b,const uint32_t *src,unsigned limit)
{
    unsigned n;
    b->source=src;
    b->code_page=(uintptr_t)src; /* loop_lookup supplies the exact page start */
    b->allow_store=!!native_enabled;
    b->has_store=0;
    b->psr_index=cpsr;
    b->always_loads=b->seen=b->branch=0;b->delta=0;
    for(n=0;n<limit;n++){
        uint32_t w=src[n];
        unsigned rn=(w>>16)&15,rd=(w>>12)&15,op=(w>>20)&31;
        if((w>>28)==15 || rd==15 || rn==15)break;
        uint32_t imm;
        if(native_enabled && (w&0x0ff0f0f0u)==0x00000090u){
            /* Plain MUL only. Legacy Rd==Rm returns zero in the interpreter. */
            rd=rn;rn=w&15;
            if(rn==15 || rd==rn || ((w>>8)&15)==15)break;
            op=36;imm=0;
        }else if(direct_memory(w)){
            if(rn==rd)break;
            /* A post-indexed load must still see the original Rm when
             * applying writeback after the memory operation. */
            if((w&0x03100000)==0x02100000 && rd==(w&15))break;
            op=(w&(1<<24))?32:33;
            imm=w&4095;
            if(!(w&(1u<<20))){
                op+=2; /* 34/35 = store pre/post */
                b->has_store=1;
            }else if((w>>28)==14)b->always_loads++;
        }else{
            if((w&0x0c000000) || (!(w&(1<<25)) &&
               (!alu_rm(w) || (!native_enabled && (w&0xff0)))))break;
            if(!alu_op(op))break;
            /* Preserve the original portable decoder when Native is off. */
            if(!native_enabled && !(0x55aa0335u&(1u<<op)))break;
            if(op>=17 && op<=23 && rd!=0)break;
            if(unary_op(op) && rn!=0)break;
            imm=arm_imm(w);
        }
        b->words[n]=w;
        b->ops[n]=(LoopOp){w,imm,op,w>>28,rn,rd};
    }
    /* Include the first unsupported word. A rewrite can extend even an
     * empty prefix, or turn a previous stop into a supported operation. */
    b->checked=n+(n<limit);
    if(n<limit){
        uint32_t w=src[n];
        b->words[n]=w;
        /* Conditional B only, never BL or an instruction changing mode.
         * Keep the signed displacement in guest words. */
        if(n && (w>>28)<15 && (w&0x0f000000)==0x0a000000){
            b->branch=1+(w>>28);
            b->delta=(int)n+2+((int32_t)(w<<8)>>8);
        }
    }
    /* A lone AL compare/test, optionally following an AL direct
     * read without writeback, is idempotent. The first iteration must
     * complete and take the back edge. The load guards reject MMIO,
     * misses and unaligned addresses before this can be used. */
    b->stable=0;
    if(b->branch && b->delta==0 && (n==1 || n==2)){
        LoopOp *test=b->ops+n-1;
        b->stable=test->cond==14 && test->op>=17 && test->op<=23 &&
            (n==1 || (b->ops[0].cond==14 && b->ops[0].op==32 && !(b->ops[0].word&(1u<<25))));
    }
    return n;
}
static inline unsigned run_decoded(const Loop *b){
    unsigned i;
    for(i=0;i<b->count;i++){
        const LoopOp *u=b->ops+i;
        if(u->cond!=14 && !flaglookup[u->cond][*pcpsr>>28])continue;
        uint32_t a=arm.reg[u->rn], v=u->imm;
        if(u->op==36){arm.reg[u->rd]=a*arm.reg[(u->word>>8)&15];continue;}
        if(u->op>=32){
            int byte=(u->word>>22)&1;
            if(u->word&(1u<<25))v=shift4(u->word);
            uint32_t adjusted=(u->word&(1u<<23))?a+v:a-v;
            uint32_t addr=(u->op&1)?a:adjusted;
            if(!byte && (addr&3))return i;
            if(u->op>=34){
                uintptr_t base=vwaddrl[addr>>12],target=base+addr;
                /* A second virtual address can map the running code.
                 * Never mutate the dispatcher's cached page in this slice. */
                if((base&3) || target-b->code_page<4096)return i;
                if(byte)*(uint8_t *)target=(uint8_t)arm.reg[u->rd];
                else *(uint32_t *)target=arm.reg[u->rd];
            }else{
                uintptr_t base=vraddrl[addr>>12];
                if(base&1)return i;
                arm.reg[u->rd]=byte?*(const uint8_t *)(base+addr):
                                    *(const uint32_t *)(base+addr);
            }
            if(u->op&1)arm.reg[u->rn]=adjusted;
            continue;
        }
        int logical=logical_flags(u->op);
        if(!(u->word&(1<<25))){
            if(!(u->word&0xff0))v=arm.reg[u->word&15];
            else v=logical?shift3(u->word):shift4(u->word);
        }else if(logical && (u->word&0xf00)){
            *pcpsr=(*pcpsr&~CFLAG)|((v>>2)&CFLAG);
        }
        uint32_t r;
        switch(u->op){
        case 0:case 1:r=a&v;break;
        case 2:case 3:r=a^v;break;
        case 4:r=a-v;break;
        case 5:r=a-v;arm_flags_sub(a,v,r);break;
        case 6:r=v-a;break;
        case 7:r=v-a;arm_flags_sub(v,a,r);break;
        case 8:r=a+v;break;
        case 9:r=a+v;arm_flags_add(a,v,r);break;
        case 10:case 11:
            r=a+v+CFSET;if(u->op==11)arm_flags_adc(a,v,r);break;
        case 12:case 13:
            r=a-v-(1u-CFSET);if(u->op==13)arm_flags_sbc(a,v,r);break;
        case 14:case 15:
            r=v-a-(1u-CFSET);if(u->op==15)arm_flags_sbc(v,a,r);break;
        case 17:case 19:
            arm_flags_logical(u->op==17?a&v:a^v);
            continue;
        case 21:arm_flags_sub(a,v,a-v);continue;
        case 23:arm_flags_add(a,v,a+v);continue;
        case 24:case 25:r=a|v;break;
        case 26:case 27:r=v;break;
        case 28:case 29:r=a&~v;break;
        case 30:case 31:r=~v;break;
        default:return i;
        }
        if(logical)arm_flags_logical(r);
        arm.reg[u->rd]=r;
    }
    return i;
}
#ifdef __riscos__
#include "compile_queue.h"
#endif
static Loop *loop_lookup(const uint32_t *src,uint32_t pc){
    Loop *b=loops+(((pc>>2)^(pc>>12))&(LOOP_COUNT-1));
    unsigned limit=1024-((pc>>2)&1023);
    if(limit>LOOP_LEN)limit=LOOP_LEN;
    if(!native_enabled && limit>12)limit=12;
    /* A mapping can change or code can be rewritten between visits.
     * Never consume a cached word from outside the current 4 KiB page. */
    uintptr_t code_page=(uintptr_t)src-(pc&4095);
    if(b->source!=src || b->code_page!=code_page || b->allow_store!=!!native_enabled ||
       b->psr_index!=(unsigned)cpsr || b->checked>limit || memcmp(src,b->words,b->checked*4)){
        b->count=decode_loop(b,src,limit);
        b->code_page=code_page;
#ifdef __riscos__
        emitted[b-loops].fn=NULL;
        emitted[b-loops].version++;
#endif
    }
    return b;
}
/* A native exit returns bit 7 for a taken branch. Bits 8+ count stores. A memory miss
 * returns only the exact number of completed instructions. */
static unsigned loop_body(Loop *b,unsigned remaining){
#ifdef __riscos__
    if(native_enabled){
        NativeLoop *entry=emitted+(b-loops);
        if(staging.pending)collect_block();
        if(b->seen<32 && ++b->seen==32)queue_block(b,entry);
        if(entry->fn){
            if(entry->linked==2)return straight_run(b,entry);
            if(entry->linked){
                unsigned span=b->count+1,limit=remaining/span;
                unsigned ret=entry->fn(arm.reg,NULL,NULL,limit);
                unsigned rounds=limit-(ret>>8),slots=rounds*span;
                native_slots+=slots;
                linked_slots+=slots;linked_calls++;
                if(b->psr_index==15)native26_slots+=slots;
                /* The low byte describes the final iteration, with
                 * completed additional iterations in the high bits. */
                return (ret&255)|((rounds-1)<<8);
            }
            unsigned result=entry->fn(arm.reg,vraddrl,vwaddrl,b->code_page);
            native_stores+=result>>8;
            result&=255;
            unsigned slots=(result&127)+(b->branch && (result&127)==b->count);
            native_slots+=slots;
            if((result&127)==b->count)native_loads+=b->always_loads;
            if(b->psr_index==15)native26_slots+=slots;
            return result;
        }
    }
#endif
    unsigned n=run_decoded(b);
    if(n==b->count && b->branch && flaglookup[b->branch-1][*pcpsr>>28])n|=128;
    return n;
}
/* Blocks cannot write the active code page or call devices. Reuse their checked words only within one arm_exec slice.
 * All control-flow targets stay in guest address space. */
static unsigned loop_run(const uint32_t *src,uint32_t pc,unsigned remaining){
    unsigned used=0;
    uint32_t here=pc,second_pc=0;
    Loop *second=NULL;
    Loop *first=loop_lookup(src,pc),*b=first;
    if(first->count<3 && !first->branch)return 0;
    while(b->count && b->count+!!b->branch<=remaining-used){
        unsigned result=loop_body(b,remaining-used),n=result&127;
        unsigned extra=result>>8;
        if(extra){
            used+=extra*(n+1);
            loop_rounds+=extra;loop_hits+=extra;
            loop_branches+=extra;loop_slots+=extra*n;
        }
        loop_hits++;loop_slots+=n;
        used+=n;
        if(n<b->count || !b->branch){
            here+=4*n;
            if(n!=LOOP_LEN || used==remaining || (here>>12)!=(pc>>12))break;
            /* Link a fall-through within this instruction budget. Always
             * revalidate the next span, including after guest stores. */
            b=loop_lookup(pccache2+(here>>2),here);
#ifdef __riscos__
            if(b->count && b->count+!!b->branch<=remaining-used)straight_links++;
#endif
            if(b->count<3 || b->branch)break;
            continue;
        }
        ++used;++loop_branches;
        if(!(result&128)){here+=4*(n+1);break;}
        here+=(uint32_t)b->delta*4;
        /* Within one 200-slot interval no device can mutate the
         * backing page. Recheck on every interval and on pending IRQ. */
        if(b->stable){
            unsigned span=n+1,skip=remaining-used;
            skip-=skip%span;
            used+=skip;spin_slots+=skip;
            break;
        }
        if(used==remaining || (here>>12)!=(pc>>12))break;
        if(here==pc){b=first;++loop_rounds;}
        else{
            /* Do not displace the active block. */
            if(!((here^pc)&((LOOP_COUNT-1)*4)))break;
            /* Once per dispatch, validate the common two-block path.
             * The cached pair is local to this guarded slice only. */
            if(second && second_pc==here)b=second;
            else{
                second_pc=here;
                second=b=loop_lookup(pccache2+(here>>2),here);
                if(b->count<3 && !b->branch)break;
            }
        }
    }
    /* A first-instruction memory miss must leave PC untouched. A fresh
     * dispatch enters with PC+8, unlike a taken branch with PC+4. */
    if(!used)return 0;
    /* Preserve flags set by the block and the caller's I/F/mode bits.
     * arm_exec performs the final ordinary +4 after this return. */
    arm.reg[15]=((here+4)&arm.r15_mask)|(arm.reg[15]&~arm.r15_mask);
    return used;
}

#include "hot.h"
#include "multiple.h"
#include "transfer.h"
#include "transfer_test.h"
#include "store_test.h"
#include "multiple_test.h"
#include "resident_test.h"
#include "strip_test.h"
#include "hot_test.h"
#include "shift_test.h"

/* Isolated benchmark. Only the private in-memory ROM copy is used.
 * Five instructions per iteration, 40 iterations per arm_exec. */
void cpu_trial_init(void) {
    const uint32_t code[]={0xe2800001,0xe0211000,0xe2822003,0xe0833001,0xeafffffa};
    memcpy(rom,code,sizeof code);
    tr_reset();
    updatemode(0x13);
    memset(arm.reg,0,sizeof arm.reg);
    arm.reg[15]=8;arm.reg[16]=0xd3;
    arm.event=0;pccache=~0u;
}
unsigned cpu_trial_result(void){return arm.reg[0];}
void cpu_trial_step(void) {
    extern uint64_t executed;
    for(int i=0;i<10;i++)arm_exec();
    executed+=2000;
}

/* Disposable probe only. Check every supported ALU operation across
 * all predicates and flag combinations, aligned and exceptional loads. */
int loop_test(void){
    /* These cases patch the ROM image directly and count the older
     * paths. translate_test.h covers the translator. */
    tr_enabled=0;
    uint32_t data[2]={0x12345678,0x87654321};
    uint32_t src[4]={0,0xe4914004,0xe3140102,0x02855004};
    unsigned ops[]={0,2,4,5,8,9,17,19,21,23,24,26,28,30};
    uint32_t saved[17],expect[17];
    pcpsr=arm.reg+16;cpsr=16;
    /* Include all possible low two page bits, the top of the
     * guest map and a nonzero offset within each page. */
    static const unsigned pages[]={0,1,0x12346,0xfffff};
    unsigned page=0;
    Loop b;
    unsigned trials=0;
    for(unsigned j=0;j<sizeof ops/sizeof *ops;j++){
        unsigned op=ops[j];
        for(unsigned cond=0;cond<15;cond++)for(unsigned imm=0;imm<2;imm++){
            src[0]=(cond<<28)|(op<<20)|((op==26||op==30)?0:0x70000)|
                   ((op>=17 && op<=23)?0:0x6000)|(imm?0x02000102:8);
            b.count=decode_loop(&b,src,4);
            if(b.count!=4)return 1;
#ifdef __riscos__
            LoopFn fn=compile_loop(&b,emitted);
            if(!fn)return 2;
#endif
            for(unsigned p=0;p<sizeof pages/sizeof *pages;p++)
            for(unsigned flags=0;flags<16;flags++)for(unsigned mode=0;mode<3;mode++){
                page=pages[p];
                uintptr_t prev=vraddrl[page];
                for(unsigned i=0;i<17;i++)saved[i]=0x9e3779b9u*(i+flags);
                saved[1]=(page<<12)+0x128+(mode==1);
                saved[16]=(flags<<28)|0x13;
                vraddrl[page]=mode==2?1:(uintptr_t)data-((page<<12)+0x128u);
                memcpy(arm.reg,saved,sizeof saved);
                unsigned n=run_decoded(&b);
                memcpy(expect,arm.reg,sizeof expect);
                if(n!=(mode?1:4))return 3;
#ifdef __riscos__
                memcpy(arm.reg,saved,sizeof saved);
                if(fn(arm.reg,vraddrl,vwaddrl,b.code_page)!=n || memcmp(arm.reg,expect,sizeof expect)){
                    printf("Loop mismatch op=%u cond=%u imm=%u flags=%u mode=%u\n",op,cond,imm,flags,mode);
                    return 4;
                }
#endif
                vraddrl[page]=prev;
                trials++;
            }
        }
    }
    /* Exercise the real branch dispatcher, including the exact batch
     * boundary and invalidation in both directions. This is the probe's
     * private in-memory copy, never the source ROM file. */
    const uint32_t loop[]={0xe2800001,0xe2544001,0x12855001,0xe0211003,0xeafffffa};
    memcpy(rom,loop,sizeof loop);
    updatemode(0x13);
    memset(arm.reg,0,sizeof arm.reg);
    arm.reg[15]=8;arm.reg[16]=0xd3;arm.reg[4]=40;
    arm.event=0;pccache=~0u;
    native_enabled=1;
    arm_exec();
    if(arm.reg[0]!=40 || arm.reg[5]!=39 || PC || !loop_slots)return 5;
#ifdef __riscos__
    if(!native_slots)return 6;
#endif
    rom[0]=0xe2800002;
    arm_exec();
    if(arm.reg[0]!=120 || PC)return 7;
    rom[0]=0xe1a0000f;
    arm_exec();
    if(arm.reg[0]!=8 || PC)return 8;
    unsigned old_hits=loop_hits;
    rom[0]=loop[0];
    arm_exec();
    if(arm.reg[0]!=48 || PC || loop_hits==old_hits)return 9;
    /* Forward BNE skips two traps. Back edge repeats until the
     * exact 200th slot where BNE falls through. */
    const uint32_t split[]={0xe2800001,0xe3500000,0x1a000001,
                            0xe1a0200f,0xe1a0300f,0xe2544001,0x1afffff8};
    memcpy(rom,split,sizeof split);
    unsigned prior=loop_rounds;
    arm.reg[0]=arm.reg[2]=arm.reg[3]=0;arm.reg[4]=40;
    arm_exec();
    if(PC!=28 || arm.reg[0]!=40 || arm.reg[2] || arm.reg[3] || arm.reg[4] || loop_rounds==prior)return 10;
    cpu_trial_init();cpu_trial_step();
    if(PC || cpu_trial_result()!=400)return 11;
    /* SMLAL and SMLALS with a negative operand, through the interpreter:
     * -2 * 3 + 1. GCC 4.7 once turned these into unsigned UMLAL. */
    for(unsigned flags=0;flags<2;flags++){
        rom[0]=0xe0e10392u|(flags<<20);rom[1]=0xeafffffe;
        arm.reg[0]=1;arm.reg[1]=0;arm.reg[2]=0xfffffffeu;arm.reg[3]=3;
        arm.reg[15]=8;pccache=~0u;
        arm_exec();
        if(arm.reg[0]!=0xfffffffbu || arm.reg[1]!=0xffffffffu)return 19;
    }
    puts("PASS signed multiply accumulate");
    cpu_trial_init();cpu_trial_step();
    unsigned initial=spin_slots;
    rom[0]=0xe3500001;rom[1]=0x1afffffd;
    arm.reg[0]=0;arm_exec();
    if(spin_slots==initial || PC || arm.reg[0])return 12;
    arm.reg[0]=1;
    rom[2]=0xe2822001;rom[3]=0xeafffffe;
    arm_exec();
    if(PC!=12 || arm.reg[2]!=1201)return 13;
    /* Identical 26-bit programs through the ordinary interpreter and
     * fast path, including user/SVC mode, IRQ/FIQ masks and all NZCV.
     * Reuse the same ROM address as the 32-bit dispatch test. */
    const uint32_t code26[]={0xe2800001,0x20211000,0xe2822003,0xe2544001,0x1afffffa};
    memcpy(rom,code26,sizeof code26);
#ifdef __riscos__
    unsigned before26=native26_slots;
#endif
    for(unsigned mode=0;mode<4;mode+=3){
        updatemode(mode);
        for(unsigned flags=0;flags<16;flags++)for(unsigned mask=0;mask<4;mask++){
            for(unsigned i=0;i<17;i++)saved[i]=0x92345678u*(i+1);
            saved[15]=(flags<<28)|(mask<<26)|8|mode;
            saved[16]=0x90000000u|mode;saved[4]=40;
            for(unsigned fast=0;fast<2;fast++){
                memcpy(arm.reg,saved,sizeof saved);
                native_enabled=fast;arm.event=0;pccache=~0u;
                arm_exec();
                if(!fast)memcpy(expect,arm.reg,sizeof expect);
                else if(PC!=20 || memcmp(arm.reg,expect,sizeof expect))return 14;
            }
        }
    }
#ifdef __riscos__
    if(native26_slots==before26)return 15;
#endif
    uint32_t loads[]={0xe5912000,0xe2822001,0xeafffffc};
    if(decode_loop(&b,loads,3)!=2)return 16;
    updatemode(0x13);
    if(decode_loop(&b,loads,3)!=2)return 17;
    int check;
    /* Repeat with high data pages and a 26-bit PC. The fallback
     * cases include a different, unmapped virtual address. */
    for(unsigned i=0;i<2;i++){
        unsigned area=i?0xc0000000u:0;
        check=transfer_test(area);if(check)return check;
        check=load_test(area);if(check)return check;
        check=store_test(area);if(check)return check;
        check=multiple_test(area);if(check)return check;
    }
    puts("PASS low and high data map comparisons");
    check=resident_test();if(check)return check;
    check=hot_test();if(check)return check;
    check=shifted_test();if(check)return check;
    check=strip_test();if(check)return check;
    cpu_trial_init();cpu_trial_step();
    if(PC || cpu_trial_result()!=400)return 18;
    puts("PASS 26-bit ARM loops vs interpreter, 128 states and 32-bit re-entry");
    puts("PASS stable spin detection, changed predicate and wake");
    puts("PASS split loop, conditional exit and CPU trial");
    puts("PASS dispatch boundaries and code changes");
    check=translate_test();if(check)return check;
#ifdef __riscos__
    emitted[0].fn=NULL;
    printf("PASS native A32 vs decoded %u cases\n",trials);
#else
    printf("PASS decoded loads and bounds %u cases\n",trials);
#endif
    return 0;
}
#endif
