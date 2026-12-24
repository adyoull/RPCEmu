/* SPDX-License-Identifier: GPL-2.0-or-later
 * Random guest programs, run by the interpreter and by the translator.
 * Registers, flags, PC and memory are compared after every 200 slots.
 * 32-bit programs live in guest RAM and also rewrite themselves.
 * Data pages are mapped in reverse, so neighbours are never adjacent. */
#ifdef __riscos__
enum { TT_WORDS=40960, TT_PAGES=40, TT_CODE=64 };
static uint32_t tt_seed;
static uint32_t tt_random(void){
    tt_seed^=tt_seed<<13;tt_seed^=tt_seed>>17;tt_seed^=tt_seed<<5;
    return tt_seed;
}
#define TT(n) (tt_random()%(n))
static unsigned tt_reg(void){
    static const uint8_t r[]={0,4,5,6,9,10,11,12};
    return r[TT(8)];
}
/* One instruction. r1-r3 and r13 address data, r7 is a small offset,
 * r8 counts, r14 is only a return address. */
static uint32_t tt_insn(void){
    uint32_t c=(TT(3)?14u:TT(15))<<28;
    unsigned rn=1+TT(3),rd=tt_reg(),k=TT(20);
    if(k<7){
        static const uint8_t ops[]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,17,19,21,23,
                                    24,25,26,27,28,29,30,31};
        uint32_t op=ops[TT(28)],w=c|(op<<20);
        unsigned n=TT(12)?tt_reg():15;
        if((op&~1u)!=26 && (op&~1u)!=30)w|=n<<16;
        if(op<17 || op>23)w|=rd<<12;
        if(TT(2))return w|(1u<<25)|(tt_random()&0xfff);
        w|=tt_reg();
        if(!TT(3))return w;
        if(TT(4))return w|(tt_random()&0xfe0);
        return w|0x10|(tt_random()&0x60)|(TT(2)?0x700:tt_reg()<<8);
    }
    if(k<12){
        unsigned byte=TT(2),pre=TT(2),load=TT(2);
        uint32_t w=c|0x04000000u|(pre<<24)|((pre?TT(2):0)<<21)|((uint32_t)TT(2)<<23)|
                   (byte<<22)|(load<<20)|(rn<<16)|(rd<<12);
        if(!TT(16) && load)return (w&~0x012f0000u)|0x018f0000u; /* from PC */
        if(!TT(4))return w|(1u<<25)|7|(TT(3)<<7);
        return w|(TT(64)*(byte || !TT(12)?1:4));
    }
    if(k<14){
        static const uint32_t kind[]={0x000000b0u,0x001000b0u,0x001000d0u,0x001000f0u};
        uint32_t pre=TT(2),w=c|kind[TT(4)]|(pre<<24)|((pre?TT(2):0)<<21)|
                             ((uint32_t)TT(2)<<23)|(rn<<16)|(rd<<12);
        if(TT(3)){unsigned o=TT(40)*2;return w|(1u<<22)|((o&0xf0)<<4)|(o&15);}
        return w|7;
    }
    if(k<17){
        uint32_t list=tt_random()&0x5e71u&(TT(2)?0xffffu:0x71u);
        if(!list)list=0x30;
        return c|0x08000000u|((uint32_t)TT(4)<<23)|((uint32_t)TT(2)<<21)|
               ((uint32_t)TT(2)<<20)|((TT(3)?13u:rn)<<16)|(list&~0x4000u);
    }
    if(k==17){
        uint32_t w=c|0x90|((uint32_t)tt_reg()<<16)|(tt_reg()<<12)|(tt_reg()<<8)|tt_reg();
        w|=(uint32_t)TT(4)<<20;
        if(!TT(2))w|=0x00800000u|((uint32_t)TT(2)<<22);
        return w;
    }
    if(k==18){
        static const uint32_t w[]={0xe10f0000u,0xe14f0000u,0xe321f0d3u,0xe321f013u,
                                   0xe328f205u,0xe169f000u,0xe129f000u,0xe328f000u};
        unsigned i=TT(8);
        if(i==6)return 0xe128f000u|tt_reg();
        return i==5?w[i]|tt_reg():i<2?w[i]|(rd<<12):w[i];
    }
    return 0xe1a0000fu|(rd<<12);
}
/* Fast map entry for page i: page 0 is the code, the rest run backwards. */
static uintptr_t tt_view(unsigned i){
    unsigned to=i?TT_PAGES-i:0;
    return (uintptr_t)ram00+4096u*to-(0x10000000u+4096u*i);
}
/* Keep one data word beside executing code, then start executing that
 * same word through another mapping. No shortcut may survive the change. */
static int tt_word_store(void){
    const uint32_t base=0x10000000u;
    const uint8_t priv=TLB_PERM_PRIV_W;
    unsigned i,before;
    uint32_t *code=ram00+16;
    if(!mem_vrammask)return 0;
    updatemode(0x13);native_enabled=1;tr_enabled=1;arm.event=0;
    tr_reset();
    code[0]=0xe5843000u; /* str r3,[r4] */
    code[1]=0xe2800001u; /* add r0,r0,#1 */
    code[2]=0xeafffffcu; /* b back */
    memset(arm.reg,0,sizeof arm.reg);
    arm.reg[15]=base+72;arm.reg[16]=0xd3;
    arm.reg[4]=base;arm.reg[3]=0xeafffffeu;
    mem_read_map(1)[base>>12]=tt_view(0);
    mem_write_map(1)[base>>12]=0xffffffffu;
    pccache=~0u;
    if(!tr_translate(code,base+64,1))return 62;
    if(tr_may_map((uintptr_t)ram00,base,priv))return 63;
    if(tr_word_addr[3]!=base || tr_word_addr[2]==base)return 64;
    ram00[0]=0;
    if(tr_run(198)!=198 || arm.reg[0]!=66 || ram00[0]!=0xeafffffeu)return 65;
    /* A different word, a different privilege and a purge must all miss. */
    arm.reg[4]=base+64;
    if(tr_run(3) || code[0]!=0xe5843000u)return 66;
    arm.reg[4]=base;
    tr_map_changed();
    if(tr_run(3))return 67;
    tr_may_map((uintptr_t)ram00,base,priv);
    if(!tr_translate(ram00,base+4096,1) || tr_word_addr[3]==base)return 68;
    if(tr_run(3))return 69;
    before=tr_dropped;
    mem_write32(base,0xe1a00000u);
    if(tr_dropped!=before+1 || ram00[0]!=0xe1a00000u)return 70;
    /* Guard and literal space for a store-heavy block. */
    for(i=0;i<TR_LEN;i++)code[i]=0xe5843000u;
    if(!tr_translate(code,base+64,1))return 71;
    tr_reset();pccache=~0u;
    puts("PASS shared code/data word, permissions, purge, alias and code change");
    return 0;
}
static int translate_test(void){
    static uint32_t image[TT_WORDS],after[TT_WORDS];
    uint32_t code[TT_CODE],start[17],want[8][17],*home;
    unsigned trial,changes=0,before=native_slots,total=0,fast,i;
    { int error=tt_word_store();if(error)return error; }
    tr_enabled=1;tt_seed=0x2545f491u;
    for(i=0;i<TT_PAGES;i++){
        mem_read_map(1)[0x10000+i]=mem_read_map(0)[0x10000+i]=tt_view(i);
        mem_write_map(1)[0x10000+i]=mem_write_map(0)[0x10000+i]=i?tt_view(i):0xffffffffu;
    }
    for(trial=0;trial<4000;trial++){
        const int code32=trial&1;
        const uint32_t base=code32?0x10000000u+4*TT(900):4*TT(900);
        unsigned n=0,len=4+TT(24),patch;
        if((base&4095)+4*TT_CODE>4096)continue;
        home=(code32?ram00:rom)+((base&4095)>>2);
        while(n<len){
            unsigned k=TT(14);
            if(k==0){                           /* skip forwards */
                code[n++]=((uint32_t)TT(15)<<28)|0x0a000000u|TT(2);
                code[n++]=tt_insn();code[n++]=tt_insn();code[n++]=tt_insn();
            }else if(k==1){                     /* computed jump over 0-3 words */
                code[n++]=0xe2070003u|((uint32_t)4<<12);
                code[n++]=0xe08ff104u;
                code[n++]=tt_insn();code[n++]=tt_insn();code[n++]=tt_insn();code[n++]=tt_insn();
            }else code[n++]=tt_insn();
        }
        patch=n;code[n++]=0xe2800001u;          /* rewritten below */
        code[n]=0xeb000000u|(TT(2)?3:6);n++;    /* call one of two routines */
        code[n++]=0xe2588001u;
        code[n]=0x1a000000u|((0u-(n+2))&0xffffffu);n++;
        code[n++]=0xeafffffeu;
        code[n++]=0xe1a00000u;
        code[n++]=0xe92d4070u;                  /* push, work, return */
        code[n++]=0xe0800004u;
        code[n++]=0xe8bd8070u;
        code[n++]=0xe0855004u;                  /* a leaf routine */
        code[n++]=0xe1a0f00eu;
        for(i=0;i<TT_WORDS;i++)image[i]=tt_random();
        for(i=0;i<17;i++)start[i]=tt_random();
        for(i=1;i<4;i++)start[i]=0x1000c000u+0x2000u*i+4*TT(512);
        start[13]=0x10014000u+4*TT(512);
        start[7]=TT(4)*4;start[8]=30+TT(60);
        start[15]=(base+8)|(code32?0:(tt_random()&0xf0000000u)|3);
        start[16]=(tt_random()&0xf0000000u)|(code32?0xd3:3);
        for(fast=0;fast<2;fast++){
            unsigned step;
            tr_reset();
            for(i=0;i<TT_PAGES;i++)
                mem_write_map(1)[0x10000+i]=mem_write_map(0)[0x10000+i]=
                    i?tt_view(i):0xffffffffu;
            memcpy(ram00,image,sizeof image);
            memcpy(home,code,4*n);
            updatemode(0x13);
            memset(arm.user_reg,0x5a,offsetof(ARMState,r15_diff)-offsetof(ARMState,user_reg));
            updatemode(code32?0x13:3);
            memcpy(arm.reg,start,sizeof start);
            for(i=0;i<16;i++)arm.spsr[i]=0x60000010u+i;
            arm.event=0;pccache=~0u;native_enabled=(int)fast;
            for(step=0;step<8;step++){
                arm_exec();
                total++;
                if(!fast)memcpy(want[step],arm.reg,sizeof start);
                else if(memcmp(want[step],arm.reg,sizeof start)){
                    printf("Translator mismatch trial %u step %u, %s-bit\n",trial,step,code32?"32":"26");
                    for(i=0;i<17;i++)if(want[step][i]!=arm.reg[i])
                        printf(" r%u %08x want %08x\n",i,(unsigned)arm.reg[i],(unsigned)want[step][i]);
                    for(i=0;i<n;i++)printf("%08x%s",(unsigned)code[i],i%8==7?"\n":" ");
                    puts("");
                    return 60;
                }
                /* The guest changes its own code between slices. */
                if(code32 && (step==2 || step==5)){
                    mem_write32(base+4*patch,step==2?0xe2800002u:0xe0400004u);
                    changes++;
                }
            }
            if(!fast)memcpy(after,ram00,sizeof after);
            else if(memcmp(after,ram00,sizeof after)){
                printf("Translator memory mismatch trial %u\n",trial);
                for(i=0;i<n;i++)printf("%08x%s",(unsigned)code[i],i%8==7?"\n":" ");
                return 61;
            }
        }
    }
    updatemode(0x13);
    memset(mem_write_map(0)+0x10000,0xff,TT_PAGES*sizeof(uintptr_t));
    memset(mem_write_map(1)+0x10000,0xff,TT_PAGES*sizeof(uintptr_t));
    memset(mem_read_map(0)+0x10000,0xff,TT_PAGES*sizeof(uintptr_t));
    memset(mem_read_map(1)+0x10000,0xff,TT_PAGES*sizeof(uintptr_t));
    tr_reset();tr_enabled=0;
    printf("PASS translator vs interpreter, %u slices, %u native slots, %u code changes\n",
           total,native_slots-before,changes/2);
    return 0;
}
#else
static int translate_test(void){return 0;}
#endif
