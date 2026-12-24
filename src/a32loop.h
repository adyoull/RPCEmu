/* SPDX-License-Identifier: GPL-2.0-or-later
 * A32 emitter for selected ALU operations and direct memory transfers.
 * r0 = guest registers, r1 = read map, r2 = write map, r3 = host base
 * of the guest code page. Store blocks preserve r4-r7 and keep the
 * last two arguments there. No guest word is executed verbatim.
 */
#include <kernel.h>
#include <swis.h>
typedef unsigned (*LoopFn)(uint32_t *,uintptr_t *,uintptr_t *,uintptr_t);
enum { EMIT_WORDS=384 };
typedef struct {
    uint32_t code[EMIT_WORDS];
    LoopFn fn;
    unsigned linked,size,version,base,stores,muls;
} NativeLoop;
static NativeLoop emitted[LOOP_COUNT],staged_image;
static LoopFn finish_code(NativeLoop *e,unsigned n){
    e->size=n;
    /* Staged words are data. Only synchronise the final executable copy. */
    if(e==&staged_image)return (LoopFn)e->code;
    if(_swix(OS_SynchroniseCodeAreas,_INR(0,2),1,e->code,e->code+n-1))return NULL;
    return (LoopFn)e->code;
}
static uint32_t forward(unsigned cond,unsigned at,unsigned dest){
    return (cond<<28)|0x0a000000u|((dest-at-2)&0xffffff);
}
#include "resident.h"
/* A fixed 12-bit guest displacement fits in two non-flag-setting A32
 * immediate operations (rotate the high nibble by 24 bits). */
static unsigned emit_offset(uint32_t *out,const LoopOp *u){
    if(u->word&(1u<<25)){
        /* r3 is scratch before translation and again after the
         * transfer. Reconstruct Operand2 with only the shift field. */
        out[0]=0xe5903000u|((u->word&15)*4);
        out[1]=((u->word&(1u<<23))?0xe0822003u:0xe0422003u)|(u->word&0xfe0);
        return 2;
    }
    uint32_t op=(u->word&(1u<<23))?0xe2822000u:0xe2422000u;
    unsigned n=0;
    if(u->imm&255)out[n++]=op|(u->imm&255);
    if(u->imm>>8)out[n++]=op|0xc00u|(u->imm>>8);
    return n;
}
static LoopFn compile_loop(const Loop *b,NativeLoop *native){
    uint32_t *out=native->code;
    native->muls=0;
    unsigned exits[LOOP_LEN*3],conditions[LOOP_LEN*3],nx=0,n=0;
    if(!b->count || b->count>LOOP_LEN)return NULL;
    if(b->psr_index!=15 && b->psr_index!=16)return NULL;
    /* Compiled entries are keyed by PSR location. For legacy guests the
     * upper four bits of R15 hold NZCV alongside the PC and control bits. */
    unsigned psr_offset=b->psr_index*4;
    if(b->has_store){
        out[n++]=0xe92d00f0; /* push {r4-r7} */
        out[n++]=0xe1a04002; /* r4 = current privilege write map */
        out[n++]=0xe1a05003; /* r5 = active code page */
        out[n++]=0xe3a07000; /* r7 = successful stores << 8 */
    }
    out[n++]=0xe5902000u|psr_offset;
    out[n++]=0xe128f002; /* msr cpsr_f,r2 */
    for(unsigned i=0;i<b->count;i++){
        const LoopOp *u=b->ops+i;
        if(u->rn>14 || u->rd>14 || u->cond>14 || n+24+13>EMIT_WORDS)return NULL;
        unsigned skip=n;
        if(u->cond!=14)n++;
        out[n++]=0xe5902000u+4*u->rn;
        if(u->op==36){
            out[n++]=0xe5903000u+4*((u->word>>8)&15);
            out[n++]=0xe00c0392u; /* MUL ip,r2,r3 */
            out[n++]=0xe580c000u+4*u->rd;
            native->muls++;
        }else if(u->op>=32){
            int store=u->op>=34;
            if(u->op>35 || (store && !b->has_store))return NULL;
            if(u->imm>4095)return NULL;
            if((u->word&(1u<<25)) && (!shifted_rm(u->word) ||
               (!store && (u->op&1) && u->rd==(u->word&15))))return NULL;
            int byte=(u->word>>22)&1;
            if(!(u->op&1))n+=emit_offset(out+n,u);
            out[n++]=0xe10fc000; /* save NZCV before alignment/page tests */
            /* Both PSR formats use the same full virtual data map,
             * just as mem_read32 and mem_write32 do. Leave unaligned
             * words to normal dispatch at the exact exit index. */
            if(!byte){
                out[n++]=0xe3120003u;
                out[n++]=0x13a02000u|i;
                conditions[nx]=1;exits[nx++]=n++;
            }
            /* A guest page indexes 32-bit host pointers. Scale only
             * after discarding all 12 offset bits. */
            out[n++]=0xe1a03622; /* mov r3,r2,lsr #12 */
            out[n++]=store?0xe7943103u:0xe7913103u; /* ldr r3,[map,r3,lsl #2] */
            out[n++]=store?0xe3130003u:0xe3130001u; /* reject tagged map */
            out[n++]=0x13a02000u|i;
            conditions[nx]=1;exits[nx++]=n++;
            if(store){
                /* Compare translated host addresses, not virtual pages.
                 * Only write after all guards. A miss replays this exact
                 * instruction with its original base and flags. */
                out[n++]=0xe0833002; /* add r3,r3,r2 */
                out[n++]=0xe0436005; /* sub r6,r3,r5 */
                out[n++]=0xe1b06626; /* movs r6,r6,lsr #12 */
                out[n++]=0x03a02000u|i;
                conditions[nx]=0;exits[nx++]=n++;
                out[n++]=0xe5906000u+4*u->rd;
                out[n++]=byte?0xe5c36000u:0xe5836000u; /* strb / str r6,[r3] */
                out[n++]=0xe2877c01; /* add r7,r7,#256 */
            }else{
                out[n++]=byte?0xe7d33002u:0xe7933002u; /* ldrb / ldr */
                out[n++]=0xe5803000u+4*u->rd;
            }
            /* Pre-indexed loads still have the adjusted address in r2.
             * Commit it only after the alignment and mapping checks pass. */
            if(u->op&1)n+=emit_offset(out+n,u);
            if((u->op&1) || (u->word&(1u<<21)))
                out[n++]=0xe5802000u+4*u->rn;
            out[n++]=0xe128f00c;
        }else{
            unsigned op=u->op;
            if(!alu_op(op))return NULL;
            int compare=op>=17 && op<=23;
            uint32_t insn=0xe0000000u|(op<<20);
            if(!unary_op(op))insn|=2<<16;
            if(!compare)insn|=2<<12;
            if(u->word&(1<<25))insn|=(1<<25)|(u->word&4095);
            else{
                out[n++]=0xe5903000u+4*(u->word&15);
                if(!alu_rm(u->word))return NULL;
                insn|=3;
                if(u->word&16){
                    out[n++]=0xe590c000u|(((u->word>>8)&15)*4);
                    insn|=0xc00u|(u->word&0x70);
                }else insn|=u->word&0xfe0;
            }
            out[n++]=insn;
            if(!compare)out[n++]=0xe5802000u+4*u->rd;
        }
        if(u->cond!=14)out[skip]=forward(u->cond^1,skip,n);
    }
    out[n++]=0xe3a02000u|b->count;
    /* Only encode the guest predicate. The bounded C dispatcher
     * handles the displacement and counts the branch slot. */
    if(b->branch)out[n++]=((b->branch-1)<<28)|0x03822080u;
    out[n++]=0xe10fc000; /* early exits already have pre-access flags in ip */
    for(unsigned j=0;j<nx;j++)out[exits[j]]=forward(conditions[j],exits[j],n);
    out[n++]=0xe5903000u|psr_offset;
    out[n++]=0xe3c3320f; /* bic r3,r3,#0xf0000000 */
    out[n++]=0xe20cc20f; /* and ip,ip,#0xf0000000 */
    out[n++]=0xe183300c;
    out[n++]=0xe5803000u|psr_offset;
    if(b->has_store){
        out[n++]=0xe1822007; /* orr r2,r2,r7 */
        out[n++]=0xe8bd00f0; /* pop {r4-r7} */
    }
    out[n++]=0xe1a00002;
    out[n++]=0xe12fff1e;
    return finish_code(native,n);
}
