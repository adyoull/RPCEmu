/* SPDX-License-Identifier: GPL-2.0-or-later
 * Probe-only differential tests. Each 26-bit baseline runs through
 * arm_exec with native mode disabled, bypassing the decoder entirely. */
static int transfer_test(unsigned area){
    static uint32_t buf[2048],expected[2048];
    unsigned runs=0;
    uint32_t saved[17],regs[17];
    const uint32_t low=area+0x120000,high=area+0x130000;
    updatemode(3);
    uintptr_t read[2],write[2];
    for(unsigned p=0;p<2;p++){
        read[p]=vraddrl[(low>>12)+p];write[p]=vwaddrl[(high>>12)+p];
    }
    for(unsigned words=1;words<=8;words++)
    for(unsigned scenario=0;scenario<8;scenario++){
        unsigned first=scenario&1?1:0,mask=((1u<<words)-1)<<first;
        unsigned step=scenario==3?4*words:1;
        rom[0]=0xe8b90000|mask;rom[1]=0xe8aa0000|mask;
        rom[2]=0xe25bb000|step;rom[3]=0x1afffffb;
        for(unsigned i=0;i<17;i++)saved[i]=0x294a89cdu*(i+1);
        saved[9]=low+(scenario==4?4088:128);
        saved[10]=high+(scenario==5?4092:scenario==6?132:scenario==7?124:192);
        saved[11]=scenario==2?0:scenario==1?99:50*step;
        saved[15]=0x9c00000b;saved[16]=3;
        for(unsigned fast=0;fast<2;fast++){
            for(unsigned i=0;i<2048;i++)buf[i]=0xbda4u*i+words;
            for(unsigned p=0;p<2;p++){
                vraddrl[(low>>12)+p]=(uintptr_t)buf-low;
                vwaddrl[(high>>12)+p]=(uintptr_t)buf-high;
            }
            memcpy(arm.reg,saved,sizeof saved);
            native_enabled=fast;arm.event=0;pccache=~0u;
            arm_exec();
            if(!fast){
                memcpy(expected,buf,sizeof expected);memcpy(regs,arm.reg,sizeof regs);
            }else if(memcmp(expected,buf,sizeof expected) || memcmp(regs,arm.reg,sizeof regs)){
                printf("Transfer mismatch width=%u case=%u pc=%08x\n",words,scenario,PC);
                return 21;
            }
        }
        runs++;
    }
#ifdef __riscos__
    if(!native_copy_slots || !native_copy_bytes)return 22;
#endif
    /* Advancing beyond the budget, crossing a page or hitting a tagged
     * map must not make even a partial change to the guest state. */
    saved[9]=low;saved[10]=high;saved[11]=2;
    for(unsigned bad=0;bad<15;bad++){
        uint32_t code[]={0xe8b900ff,0xe8aa00ff,0xe25bb001,0x1afffffb};
        unsigned budget=199,pc=0;
        memcpy(arm.reg,saved,sizeof saved);
        vraddrl[low>>12]=(uintptr_t)buf-low;
        vwaddrl[high>>12]=(uintptr_t)buf-high;
        arm.event=0;
        switch(bad){
        case 0:budget=3;break;
        case 1:arm.reg[9]+=4092;break;
        case 2:arm.reg[10]+=4092;break;
        case 3:arm.reg[10]++;break;
        case 4:vraddrl[low>>12]|=1;break;
        case 5:vwaddrl[high>>12]|=2;break;
        case 6:vwaddrl[high>>12]=(uintptr_t)code-high;break;
        case 7:arm.reg[9]|=1u<<26;break;
        case 8:code[0]^=1;break;
        case 9:code[1]^=1u<<22;break;
        case 10:code[2]=0xe25aa001;break;
        case 11:arm.event=1;break;
        case 12:pc=4092;break;
        case 13:code[3]=0xeafffffb;break;
        case 14:code[0]=0xe8b90000;code[1]=0xe8aa0000;break;
        }
        memcpy(regs,arm.reg,sizeof regs);memcpy(expected,buf,sizeof buf);
        if(transfer_run(code,pc,budget) || memcmp(regs,arm.reg,sizeof regs) ||
           memcmp(expected,buf,sizeof buf))return 23;
    }
    arm.event=0;
    for(unsigned p=0;p<2;p++){
        vraddrl[(low>>12)+p]=read[p];vwaddrl[(high>>12)+p]=write[p];
    }
    printf("PASS %u copy loops vs interpreter and 15 rejected transfers\n",runs);
    return 0;
}

static int load_test(unsigned area){
    static uint32_t data[1024];
    for(unsigned i=0;i<1024;i++)data[i]=0x89abcdefu+i*1234567u;
    uint32_t saved[17],regs[17];
    unsigned page=(area>>12)+0x334,runs=0;
    uint32_t start=page<<12;
    updatemode(3);
    uintptr_t original=vraddrl[page];
    vraddrl[page]=(uintptr_t)data-start;
    for(unsigned byte=0;byte<2;byte++)
    for(unsigned post=0;post<2;post++)
    for(unsigned positive=0;positive<2;positive++)
    for(unsigned cond=0;cond<3;cond++){
        uint32_t offset=post?(byte?1:4):(byte?0xfff:0xffc);
        uint32_t op=((cond==2?14u:cond)<<28)|0x04112000u|
            (!post<<24)|(positive<<23)|(byte<<22)|offset;
        rom[0]=op;rom[1]=0xe2833001;rom[2]=0xe0244002;rom[3]=0xeafffffb;
        for(unsigned i=0;i<17;i++)saved[i]=0x24681357u*i;
        saved[1]=post?start+2048:positive?start:start+offset;
        saved[15]=0x5c00000b;saved[16]=3;
        for(unsigned fast=0;fast<2;fast++){
            memcpy(arm.reg,saved,sizeof saved);
            arm.event=0;pccache=~0u;native_enabled=fast;
            arm_exec();
            if(!fast)memcpy(regs,arm.reg,sizeof regs);
            else if(memcmp(regs,arm.reg,sizeof regs)){
                printf("Load mismatch opcode=%08x\n",op);return 24;
            }
        }
        runs++;
    }
    /* Force an exit after one arithmetic instruction. In particular
     * neither post-index writeback nor an NZCV change may leak. */
    Loop b;
    uint32_t program[]={0xe2544001,0xe4912004,0xe2855001};
    b.count=decode_loop(&b,program,3);
    if(b.count!=3)return 25;
#ifdef __riscos__
    static NativeLoop tmp;
    LoopFn fn=compile_loop(&b,&tmp);
    if(!fn || !native_loads)return 26;
#endif
    for(unsigned bad=0;bad<3;bad++){
        saved[4]=1;saved[1]=start+(bad==0?1:bad==1?0x4000000:0);
        vraddrl[page]=bad==2?1:(uintptr_t)data-start;
        memcpy(arm.reg,saved,sizeof saved);
        if(run_decoded(&b)!=1 || arm.reg[1]!=saved[1] || arm.reg[2]!=saved[2] ||
           arm.reg[4]!=0 || (arm.reg[15]>>28)!=6)return 27;
#ifdef __riscos__
        memcpy(regs,arm.reg,sizeof regs);memcpy(arm.reg,saved,sizeof saved);
        if(fn(arm.reg,vraddrl,vwaddrl,b.code_page)!=1 || memcmp(regs,arm.reg,sizeof regs))return 28;
#endif
    }
    vraddrl[page]=original;
    uint32_t reject[]={0xe4b12004,0xe5b12004,0xe4911004,0xe591f000,0xe59f1000};
    for(unsigned i=0;i<5;i++)if(decode_loop(&b,reject+i,1))return 29;
    printf("PASS %u legacy loads vs interpreter and eight fallback cases\n",runs);
    return 0;
}
