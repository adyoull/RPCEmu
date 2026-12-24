/* SPDX-License-Identifier: GPL-2.0-or-later
 * Compile a single-block arithmetic back edge. r0 points to arm.reg,
 * r3 is the remaining iteration budget, ip holds the guest NZCV. No
 * memory access except fixed register slots and the balanced stack save.
 * Never let a guest register number select a host PC, SP, SL or FP. */
static LoopFn compile_resident(const Loop *b,NativeLoop *entry){
    unsigned base=15,stores=0,muls=0;
    int strip=!b->branch;
    int exit_branch=b->branch && b->delta;
    if((strip && b->count<8) || (exit_branch && b->count<2) ||
       b->branch>15 || b->stable || !b->count ||
       b->count>LOOP_LEN || (b->psr_index!=15 && b->psr_index!=16))return NULL;
    static const unsigned host[]={1,2,4,5,6,7,8,9};
    unsigned map[16]={0},live=0,dirty=0;
    int full_flags=0,needs_flags=0;
    for(unsigned i=0;i<b->count;i++){
        const LoopOp *u=b->ops+i;
        unsigned op=u->op;
        if(op==36){
            if(!full_flags && u->cond!=14)needs_flags=1;
            live|=1u<<u->rn | 1u<<((u->word>>8)&15);
            dirty|=1u<<u->rd;muls++;continue;
        }
        if(strip && (op==32 || op==34) && u->cond==14 &&
           !(u->word&0x02400fffu) && (base==15 || base==u->rn)){
            base=u->rn;
            if(op==32)dirty|=1u<<u->rd;
            else{live|=1u<<u->rd;stores++;}
            continue;
        }
        if(!alu_op(op))return NULL;
        if(u->cond>14 || u->rn>14 || u->rd>14)return NULL;
        if(!full_flags && (u->cond!=14 || (op>=10 && op<=15)))needs_flags=1;
        if(u->cond==14 && (op==5 || op==9 || op==21 || op==23))full_flags=1;
        if(!unary_op(op))live|=1u<<u->rn;
        if(!(u->word&(1u<<25))){
            if(!alu_rm(u->word))return NULL;
            if(u->word&16)live|=1u<<((u->word>>8)&15);
            live|=1u<<(u->word&15);
        }
        if(op<17 || op>23)dirty|=1u<<u->rd;
    }
    if(dirty&(1u<<base))return NULL;
    entry->base=base;entry->stores=stores;entry->muls=muls;
    /* A register overwritten unconditionally before its first use has
     * no input value. A predicated write must preserve the old value. */
    unsigned inputs=0,defined=0;
    for(unsigned i=0;i<b->count;i++){
        const LoopOp *u=b->ops+i;
        unsigned op=u->op,reads=0;
        if(op==36)reads=(1u<<u->rn)|(1u<<((u->word>>8)&15));
        else if(op==34)reads=1u<<u->rd;
        else if(op!=32){
            if(!unary_op(op))reads=1u<<u->rn;
            if(!(u->word&(1u<<25))){
                reads|=1u<<(u->word&15);
                if(u->word&16)reads|=1u<<((u->word>>8)&15);
            }
        }
        inputs|=reads&~defined;
        if(op!=34 && (op<17 || op>23) && u->cond==14)defined|=1u<<u->rd;
    }
    inputs|=dirty&~defined;
    live|=dirty;
    /* Work backwards across the whole linked span. Discard only pure
     * writes whose result is overwritten on every path. A strip has one
     * invariant ordinary RAM word, guarded before entry. A load with a
     * dead result and overwritten stores to that same word are invisible
     * to the guest between device boundaries. Never omit flag writes. */
    unsigned char omit[LOOP_LEN]={0};
    unsigned needed=dirty,word_needed=1;
    for(unsigned i=b->count;i--;){
        const LoopOp *u=b->ops+i;
        unsigned op=u->op,bit=1u<<u->rd;
        if(op==34){
            if(!word_needed)omit[i]=1;
            else needed|=bit;
            word_needed=0;
            continue;
        }
        if((op==32 || (op<32 && !(op&1))) && u->cond==14 && !(needed&bit)){
            omit[i]=1;
            continue;
        }
        if(u->cond==14 && (op<17 || op>23))needed&=~bit;
        if(op==32){word_needed=1;continue;}
        if(op==36){
            needed|=(1u<<u->rn)|(1u<<((u->word>>8)&15));
            continue;
        }
        if(!unary_op(op))needed|=1u<<u->rn;
        if(!(u->word&(1u<<25))){
            needed|=1u<<(u->word&15);
            if(u->word&16)needed|=1u<<((u->word>>8)&15);
        }
    }
    unsigned k=0;
    for(unsigned bits=live;bits;bits&=bits-1){
        if(k==8)return NULL;
        map[__builtin_ctz(bits)]=host[k++];
    }
    unsigned save=k<=2?0:k<=4?0x30:k<=6?0xf0:0x3f0;
    uint32_t *out=entry->code;
    unsigned n=0,psr=b->psr_index*4;
    if(save)out[n++]=0xe92d0000u|save;
    for(unsigned i=0;i<15;i++)if(inputs&(1u<<i))
        out[n++]=0xe5900000u|(map[i]<<12)|(4*i);
    out[n++]=0xe590c000u|psr;
    unsigned again=n;
    out[n++]=0xe128f00c; /* msr cpsr_f,ip */
    /* Skip flag restoration on the back edge only when unconditional
     * arithmetic overwrites NZCV before any predicate can observe it. */
    if(full_flags && !needs_flags)again=n;
    for(unsigned i=0;i<b->count;i++){
        const LoopOp *u=b->ops+i;
        unsigned op=u->op;
        if(omit[i])continue;
        uint32_t insn=((uint32_t)u->cond<<28)|(op<<20);
        if(op==36){
            out[n++]=((uint32_t)u->cond<<28)|0x90u|(map[u->rd]<<16)|
                     (map[(u->word>>8)&15]<<8)|map[u->rn];
            continue;
        }
        if(op==32 || op==34){
            out[n++]=(op==32?0xe5930000u:0xe5830000u)|(map[u->rd]<<12);
            continue;
        }
        if(!unary_op(op))insn|=map[u->rn]<<16;
        if(op<17 || op>23)insn|=map[u->rd]<<12;
        if(u->word&(1u<<25))insn|=(1u<<25)|(u->word&4095);
        else{
            insn|=map[u->word&15];
            if(u->word&16)insn|=(u->word&0x70)|(map[(u->word>>8)&15]<<8);
            else insn|=u->word&0xfe0;
        }
        out[n++]=insn;
    }
    out[n++]=0xe10fc000; /* mrs ip,cpsr */
    unsigned cond=b->branch?b->branch-1:0;
    /* Only a self-loop can repeat in the generated routine. For every
     * other branch return its predicate to the bounded dispatcher. */
    if(!strip && !exit_branch){
    out[n++]=0xe2433001; /* sub r3,r3,#1, keep guest flags */
    if(cond!=14){out[n]=forward(cond^1,n,n+3);n++;}
    out[n++]=0xe3530000; /* cmp r3,#0 */
    out[n]=forward(1,n,again);n++;
    }
    for(unsigned i=0;i<15;i++)if(dirty&(1u<<i))
        out[n++]=0xe5800000u|(map[i]<<12)|(4*i);
    out[n++]=0xe128f00c; /* restore predicate for final branch result */
    out[n++]=0xe5901000u|psr;
    out[n++]=0xe3c1120f; /* bic r1,r1,#0xf0000000 */
    out[n++]=0xe20cc20f;
    out[n++]=0xe181100c;
    out[n++]=0xe5801000u|psr;
    out[n++]=0xe3a00000u|b->count;
    if(!strip){
    out[n++]=(cond<<28)|0x03800080u;
    if(!exit_branch)out[n++]=0xe1800403; /* orr r0,r0,r3,lsl #8 */
    }
    if(save)out[n++]=0xe8bd0000u|save;
    out[n++]=0xe12fff1e;
    return finish_code(entry,n);
}
