/* SPDX-License-Identifier: GPL-2.0-or-later */
static int hot_test(void){
    static uint32_t data[2048],expect[2048];
    uint32_t saved[17],regs[17];
    const unsigned start=0x370000,page=start>>12;
    unsigned runs=0,timer_runs=0;
    for(unsigned legacy=0;legacy<2;legacy++){
        updatemode(legacy?3:0x13);
        uintptr_t original[2]={vwaddrl[page],vwaddrl[page+1]};
        for(unsigned i=0;i<17;i++)saved[i]=0xaa315327u*(i+1);
        vwaddrl[page]=vwaddrl[page+1]=(uintptr_t)data-start;
        unsigned prior=fill_slots;
        for(unsigned width=1;width<=8;width++)for(unsigned j=0;j<8;j++){
            unsigned first=width<8 && (j&1);
            uint32_t mask=((1u<<width)-1)<<first;
            rom[0]=0x28a90000u|mask;rom[1]=0x88a90000u|mask;
            rom[2]=0xe2588002;rom[3]=0x2afffffb;
            rom[4]=0xeafffffe;
            saved[9]=start+(j==1?4092:j==2?4072:j==3?16:0);
            saved[8]=j==4?0:j==5?1:j==6?33:200;
            unsigned flags=j==7?0:j==4?6:2;
            saved[15]=legacy?((flags<<28)|0xc00000b):8;
            saved[16]=legacy?3:((flags<<28)|0xd3);
            for(unsigned fast=0;fast<2;fast++){
                memset(data,0x5a,sizeof data);memcpy(arm.reg,saved,sizeof saved);
                native_enabled=fast;pccache=~0u;arm.event=0;
                arm_exec();
                if(!fast){
                    memcpy(regs,arm.reg,sizeof regs);memcpy(expect,data,sizeof data);
                }else if(memcmp(regs,arm.reg,sizeof regs) || memcmp(data,expect,sizeof data)){
                    printf("Fill mismatch width=%u mode=%u case=%u\n",width,legacy,j);
                    return 60;
                }
            }
            runs++;
        }
        if(fill_slots==prior)return 61;
        /* Both aliases are writable. Prove the high address uses the
         * right data and does not wrap into the low page. */
        static uint32_t low[1024];
        unsigned high=start|0xf8000000,hi=high>>12;
        uintptr_t original_hi=vwaddrl[hi];
        vwaddrl[page]=(uintptr_t)low-start;
        vwaddrl[hi]=(uintptr_t)data-high;
        for(unsigned j=1;j<=8;j++){
            rom[0]=0x28a900ff;rom[1]=0x88a900ff;
            unsigned flags=2;
            saved[8]=j*4;saved[9]=high+4*j;
            saved[15]=legacy?((flags<<28)|0xc00000b):8;
            saved[16]=legacy?3:((flags<<28)|0xd3);
            prior=fill_slots;
            for(unsigned fast=0;fast<2;fast++){
                memset(low,0,sizeof low);memset(data,0x5a,sizeof data);
                memcpy(arm.reg,saved,sizeof saved);
                native_enabled=fast;pccache=~0u;arm.event=0;arm_exec();
                for(unsigned t=0;t<1024;t++)if(low[t])return 66;
                if(!fast){
                    memcpy(regs,arm.reg,sizeof regs);memcpy(expect,data,sizeof data);
                }else if(memcmp(regs,arm.reg,sizeof regs) || memcmp(data,expect,sizeof data) ||
                         fill_slots==prior)return 67;
            }
        }
        vwaddrl[hi]=original_hi;
        vwaddrl[page]=(uintptr_t)data-start;
        for(unsigned bad=0;bad<12;bad++){
            uint32_t code[]={0x28a900ff,0x88a900ff,0xe2588002,0x2afffffb};
            unsigned pc=0;
            arm.event=0;memcpy(arm.reg,saved,sizeof saved);
            *pcpsr=(*pcpsr&0xfffffff)|CFLAG;
            arm.reg[8]=64;arm.reg[9]=start;
            vwaddrl[page]=(uintptr_t)data-start;
            switch(bad){
            case 0:arm.reg[9]++;break;
            case 1:arm.reg[9]+=4092;break;
            case 2:vwaddrl[page]|=1;break;
            case 3:vwaddrl[page]|=2;break;
            case 4:vwaddrl[page]=(uintptr_t)code-start;break;
            case 5:arm.event=1;break;
            case 6:pc=4084;break;
            case 7:code[1]^=1;break;
            case 8:code[2]++;break;
            case 9:code[0]|=256;code[1]|=256;break;
            case 10:*pcpsr|=ZFLAG;break;
            case 11:arm.reg[8]=1;break;
            }
            memcpy(regs,arm.reg,sizeof regs);memcpy(expect,data,sizeof data);
            if(fill_run(code,pc,199) || memcmp(regs,arm.reg,sizeof regs) ||
               memcmp(data,expect,sizeof data))return 62;
        }
        arm.event=0;vwaddrl[page]=original[0];vwaddrl[page+1]=original[1];
        const uint32_t code[]={0xe5c2004c,0xe5d2e040,0xe13e0001,0x0afffffb,0xeafffffe};
        memcpy(rom,code,sizeof code);
        saved[2]=0x03200000;saved[1]=0xab;saved[14]=0;
        saved[15]=legacy?0x9c00000b:8;saved[16]=legacy?3:0x900000d3;
        prior=timer_wait_slots;
        for(unsigned fast=0;fast<2;fast++){
            memcpy(arm.reg,saved,sizeof saved);
            iomd_timer_resync(rpcemu_nsec_timer_ticks());
            iomd.t0.counter=0x8fab;iomd.t0.out_latch=0;
            native_enabled=fast;pccache=~0u;arm.event=0;arm_exec();
            if(!fast)memcpy(regs,arm.reg,sizeof regs);
            else if(memcmp(regs,arm.reg,sizeof regs) || PC || arm.reg[14]!=0xab ||
                    iomd.t0.out_latch!=0x8fab || timer_wait_slots-prior!=196)return 63;
        }
        /* A new time slice changes the sampled low byte and breaks BEQ. */
        if(timer_wait(code,0,100))return 64;
        arm_exec();
        if(PC!=16 || arm.reg[14]==0xab || timer_wait_slots-prior!=196)return 65;
        timer_runs++;
    }
    printf("PASS %u fills, 16 high addresses, 24 rejected fills, %u timer waits and wakeups\n",runs,timer_runs);
    return 0;
}
