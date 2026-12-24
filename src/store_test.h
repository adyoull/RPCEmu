/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Compare guest programs against ordinary store dispatch in both modes.
 * A load immediately observes each pre-indexed write. Post-index tests
 * advance the destination and exercise both offset directions. */
static int store_test(unsigned area){
    static uint32_t data[1024],expected[1024];
    uint32_t saved[17],regs[17];
    unsigned page=(area>>12)+0x345,start=page<<12,runs=0;
    for(unsigned legacy=0;legacy<2;legacy++){
        updatemode(legacy?3:0x13);
        uintptr_t read=vraddrl[page],write=vwaddrl[page];
        vraddrl[page]=vwaddrl[page]=(uintptr_t)data-start;
        for(unsigned byte=0;byte<2;byte++)
        for(unsigned post=0;post<2;post++)
        for(unsigned positive=0;positive<2;positive++)
        for(unsigned cond=0;cond<3;cond++){
            uint32_t offset=post?(byte?1:4):(byte?0xfff:0xffc);
            uint32_t op=((cond==2?14u:cond)<<28)|0x04012000u|
                (!post<<24)|(positive<<23)|(byte<<22)|offset;
            rom[0]=op;
            rom[1]=post?0xe2833001:(op&0x0fff0fffu)|0xe0103000u;
            rom[2]=0xe2822001;rom[3]=0xeafffffb;
            for(unsigned i=0;i<17;i++)saved[i]=0x24681357u*i;
            saved[1]=post?start+2048:positive?start:start+offset;
            saved[15]=legacy?0x5c00000b:8;saved[16]=legacy?3:0x500000d3;
#ifdef __riscos__
            unsigned before=native_stores;
#endif
            for(unsigned fast=0;fast<2;fast++){
                memset(data,0xa5,sizeof data);
                memcpy(arm.reg,saved,sizeof saved);
                arm.event=0;pccache=~0u;native_enabled=fast;
                arm_exec();
                if(!fast){
                    memcpy(regs,arm.reg,sizeof regs);memcpy(expected,data,sizeof data);
                }else if(memcmp(regs,arm.reg,sizeof regs) || memcmp(expected,data,sizeof data)){
                    printf("Store mismatch %08x legacy=%u\n",op,legacy);return 30;
                }
            }
#ifdef __riscos__
            if((native_stores!=before)!=(cond!=1))return 31;
#endif
            runs++;
        }
        vraddrl[page]=read;vwaddrl[page]=write;
    }
    /* One committed write then a failed store. Check the exit index,
     * post-index base, flags, memory and success count. Use a virtual
     * alias of the executing page with an offset into its final word. */
    uint32_t code[]={0xe2544001,0xe5852000,0xe4812004,0xe2833001};
    Loop b;
    b.count=decode_loop(&b,code,4);
    if(b.count!=4 || !b.has_store)return 32;
    uintptr_t original=vwaddrl[page],other=vwaddrl[page+1];
#ifdef __riscos__
    static NativeLoop tmp;
    LoopFn fn=compile_loop(&b,&tmp);
    if(!fn)return 33;
#endif
    for(unsigned bad=0;bad<5;bad++){
        saved[4]=1;saved[5]=start+4096;
        saved[1]=start+(bad==0?1:bad==1?0x4000000:4092);
        vwaddrl[page]=(uintptr_t)data-start;
        if(bad==2)vwaddrl[page]|=1;
        if(bad==3)vwaddrl[page]|=2;
        b.code_page=bad==4?(uintptr_t)data:(uintptr_t)rom;
        memcpy(arm.reg,saved,sizeof saved);
        if(store_entry(code[2],0,(const uint32_t *)b.code_page))return 38;
        /* For alias case use a distinct buffer for the preceding write. */
        static uint32_t first[1024];
        vwaddrl[page+1]=(uintptr_t)first-start-4096;
        memset(data,0xa5,sizeof data);memcpy(expected,data,sizeof data);
        first[0]=0;memcpy(arm.reg,saved,sizeof saved);
        if(run_decoded(&b)!=2 || first[0]!=saved[2] || arm.reg[1]!=saved[1] ||
           arm.reg[4] || (arm.reg[15]>>28)!=6 || memcmp(data,expected,sizeof data))return 34;
#ifdef __riscos__
        memcpy(regs,arm.reg,sizeof regs);memcpy(arm.reg,saved,sizeof saved);
        first[0]=0;
        if(fn(arm.reg,vraddrl,vwaddrl,b.code_page)!=258 || first[0]!=saved[2] ||
           memcmp(arm.reg,regs,sizeof regs) || memcmp(data,expected,sizeof data))return 35;
#endif
    }
    if(!store_entry(code[2],0,rom))return 39;
    vwaddrl[page]=original;vwaddrl[page+1]=other;
    uint32_t reject[]={0xe4a12004,0xe5a11004,0xe4811004,0xe581f000,0xe58f1000,0xe7812013}; /* bit 4 set, not an immediate shift */
    for(unsigned i=0;i<6;i++)if(decode_loop(&b,reject+i,1))return 36;
    native_enabled=0;
    if(decode_loop(&b,code+1,1))return 37;
    native_enabled=1;
    printf("PASS %u store loops vs interpreter and 12 fallback cases\n",runs);
    return 0;
}
