/* SPDX-License-Identifier: GPL-2.0-or-later */
static int resident_test(void){
    static const uint32_t bodies[][4]={
        {0xe2811001,0xe0222001,0xe2822003,0xe2500001},
        {0x02811001,0x10822003,0xe0856004,0xe2577001},
        {0xe0211000,0x60832006,0xe3140102,0x22855003},
        {0xe1e01003,0xe04e5007,0x20886001,0x90254008},
        {0xe0945002,0x128330ff,0xe0437009,0x00898004},
        /* Carry read before an unconditional flag producer. */
        {0xe0a11002,0xe0d33004,0xe1b05413,0xe2577001},
        {0xe0f21003,0xe0911004,0x21a05312,0x33e06000},
        {0xe1b02413,0xe0c55002,0xe2566001,0x11e07005}
    };
    uint32_t code[5],initial[17],expect[17];
    unsigned runs=0;
    for(unsigned legacy=0;legacy<2;legacy++){
        updatemode(legacy?3:0x13);
        for(unsigned variant=0;variant<sizeof bodies/sizeof *bodies;variant++)
        for(unsigned cond=0;cond<15;cond++){
            memcpy(code,bodies[variant],16);
            code[4]=(cond<<28)|0x0afffffau;
            Loop b;
            b.count=decode_loop(&b,code,5);
            if(b.count!=4 || b.branch!=cond+1 || b.delta)return 50;
#ifdef __riscos__
            static NativeLoop tmp;
            LoopFn fn=compile_resident(&b,&tmp);
            if(!fn)return 51;
#endif
            for(unsigned flags=0;flags<16;flags++)
            for(unsigned limit=1;limit<=39;limit+=2){
                for(unsigned i=0;i<17;i++)initial[i]=0x8acdb731u*(i+1+flags);
                initial[0]=initial[7]=1+flags;
                initial[15]=legacy?((flags<<28)|0xc12345bu):0x123458;
                initial[16]=legacy?3:((flags<<28)|0xd3);
                memcpy(arm.reg,initial,sizeof initial);
                unsigned left=limit,taken;
                do{
                    if(run_decoded(&b)!=4)return 52;
                    left--;
                    taken=flaglookup[cond][*pcpsr>>28]!=0;
                }while(taken && left);
                memcpy(expect,arm.reg,sizeof expect);
#ifdef __riscos__
                memcpy(arm.reg,initial,sizeof initial);
                unsigned ret=fn(arm.reg,NULL,NULL,limit);
                if(ret!=((left<<8)|(taken<<7)|4) || memcmp(expect,arm.reg,sizeof expect)){
                    printf("Link mismatch legacy=%u case=%u cond=%u flags=%u budget=%u ret=%u left=%u\n",
                           legacy,variant,cond,flags,limit,ret,left);
                    return 53;
                }
#endif
                runs++;
            }
        }
    }
#ifdef __riscos__
    if(!linked_calls || !linked_slots)return 54;
    printf("PASS %u resident A32 comparisons\n",runs);
#else
    printf("PASS %u resident reference cases\n",runs);
#endif
    return 0;
}
