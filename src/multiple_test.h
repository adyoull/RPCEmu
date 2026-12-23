/* SPDX-License-Identifier: GPL-2.0-or-later
 * Private probe. Compare actual decoded ARM instructions and the portable
 * path against the existing per-instruction interpreter helpers. */
static int multiple_test(unsigned area){
    static uint32_t data[1024],expected[1024],initial[1024];
    static const unsigned lists[]={
        3,0x0007,0x00f0,0x01f0,0x4ff0,0x5555,0x5fff,0x4001,
        0x001f,0x003f,0x007f,0x00ff,0x01ff,0x03ff,0x07ff,0x0fff
    };
    uint32_t saved[17],reference[17];
    unsigned page=(area>>12)+0x356,start=page<<12,runs=0;
    for(unsigned legacy=0;legacy<2;legacy++){
        updatemode(legacy?3:0x13);
        uintptr_t read=vraddrl[page],write=vwaddrl[page];
        vraddrl[page]=vwaddrl[page]=(uintptr_t)data-start;
        for(unsigned i=0;i<1024;i++)initial[i]=0xa5113300u^(0x10204081u*i);
        for(unsigned load=0;load<2;load++)
        for(unsigned which=0;which<sizeof lists/sizeof lists[0];which++)
        for(unsigned pcbit=0;pcbit<2;pcbit++)
        for(unsigned mode=0;mode<4;mode++)
        for(unsigned wb=0;wb<2;wb++){
            unsigned w=0xe80d0000u|(load<<20)|(wb<<21)|(mode<<23)|
                       lists[which]|(pcbit<<15);
            unsigned bytes=arm_ldm_stm_offset(w);
            unsigned a=start+((mode&2)?4096-bytes:0);
            unsigned base=(mode&1)?a-((mode&2)?4:0):a+bytes-((mode&2)?0:4);
            unsigned end=(mode&1)?base+bytes:base-bytes;
            for(unsigned i=0;i<17;i++)saved[i]=0x574917edu*(i+3);
            saved[13]=base;saved[15]=legacy?0xac00010b:0x108;
            saved[16]=legacy?3:0xb00000d3;
            arm.event=0;native_enabled=0;
            memcpy(arm.reg,saved,sizeof saved);memcpy(data,initial,sizeof data);
            if(load)arm_load_multiple(w,a,end);else arm_store_multiple(w,a,end);
            memcpy(reference,arm.reg,sizeof reference);memcpy(expected,data,sizeof data);
            if(multi_run(w,a,end,bytes))return 40;
            native_enabled=1;
            memcpy(arm.reg,saved,sizeof saved);memcpy(data,initial,sizeof data);
            unsigned tries=0;
            while(!multi_run(w,a,end,bytes)){
                if(++tries>=8 || memcmp(arm.reg,saved,sizeof saved) ||
                   memcmp(data,initial,sizeof data))return 41;
            }
            if(memcmp(reference,arm.reg,sizeof reference) || memcmp(data,expected,sizeof data)){
                printf("Multiple mismatch %08x legacy=%u\n",w,legacy);
                return 42;
            }
            runs++;
        }
        /* Actual fetch/dispatch: push, conditional pop, skipped store,
         * pop with PC to skip a trap, then branch back. 40 iterations. */
        const uint32_t prog[]={0xe92d40f0,0x08bd40f0,0x192d0003,0xe891800c,
                              0xe2800001,0xeafffff9};
        memcpy(rom,prog,sizeof prog);
        saved[1]=start+64;saved[13]=start+1024;
        saved[15]=legacy?0x5c00000b:8;saved[16]=legacy?3:0x500000d3;
#ifdef __riscos__
        unsigned l0=native_ldm,s0=native_stm;
#endif
        for(unsigned fast=0;fast<2;fast++){
            memcpy(arm.reg,saved,sizeof saved);memcpy(data,initial,sizeof data);
            data[18]=20;native_enabled=fast;arm.event=0;pccache=~0u;
            arm_exec();
            if(PC || arm.reg[0]!=saved[0] || arm.reg[13]!=saved[13] ||
               arm.reg[2]!=data[16] || arm.reg[3]!=data[17])return 43;
            if(!fast){
                memcpy(reference,arm.reg,sizeof reference);memcpy(expected,data,sizeof data);
            }else if(memcmp(reference,arm.reg,sizeof reference) ||
                     memcmp(data,expected,sizeof data))return 44;
        }
#ifdef __riscos__
        /* The five-word push and pop can compile after seven cold
         * calls. The three-word LDM including PC uses the interpreter. */
        if(native_ldm-l0<33 || native_ldm-l0>40 ||
           native_stm-s0<33 || native_stm-s0>40)return 45;
#endif
        vraddrl[page]=read;vwaddrl[page]=write;
    }
    uintptr_t read=vraddrl[page],write=vwaddrl[page];
    for(unsigned bad=0;bad<12;bad++){
        uint32_t w=0xe8ad0003,a=start;
        vraddrl[page]=vwaddrl[page]=(uintptr_t)data-start;
        arm.event=0;
        switch(bad){
        case 0:w|=1<<22;break;
        case 1:w|=1<<13;break;
        case 2:w|=2<<16;break;
        case 3:w&=~3u;break;
        case 4:w&=~2u;break;
        case 5:a++;break;
        case 6:a+=4092;break;
        case 7:a|=1u<<26;break;
        case 8:vwaddrl[page]|=1;break;
        case 9:vwaddrl[page]|=2;break;
        case 10:w|=1<<20;vraddrl[page]|=1;break;
        case 11:arm.event=0x40;break;
        }
        memcpy(reference,arm.reg,sizeof reference);memcpy(expected,data,sizeof data);
        for(unsigned attempt=0;attempt<9;attempt++)
            if(multi_run(w,a,start+8,arm_ldm_stm_offset(w)) ||
               memcmp(reference,arm.reg,sizeof reference) ||
               memcmp(data,expected,sizeof data))return 46;
    }
    arm.event=0;vraddrl[page]=read;vwaddrl[page]=write;
    printf("PASS %u LDM/STM comparisons, 2 dispatch programs and 12 fallbacks\n",runs);
    return 0;
}
