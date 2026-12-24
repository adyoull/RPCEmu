/* SPDX-License-Identifier: GPL-2.0-or-later */
static int palette_test(void){
    static uint32_t table[1024];
    const unsigned start=0x370000,page=start>>12;
    uint32_t saved[17],ref[17];
    unsigned runs=0,loads=0;
    for(unsigned i=0;i<1024;i++)table[i]=0x93a5bbd1u*(i+1);
    for(unsigned legacy=0;legacy<2;legacy++){
        updatemode(legacy?3:0x13);
        uintptr_t old=vraddrl[page];
        vraddrl[page]=(uintptr_t)table-start;
        for(unsigned i=0;i<17;i++)saved[i]=0x86543217u*(i+1);
        for(unsigned shift=0;shift<32;shift++)for(unsigned flags=0;flags<16;flags++){
            rom[0]=0xe7d6e00e; /* LDRB lr,[r6,lr] */
            rom[1]=0xe3c770ff|(flags<<8);
            rom[2]=0xe187700e|(shift<<7);
            rom[3]=0xeafffffe;
            saved[6]=start;saved[14]=(shift*137+flags)&4095;
            saved[15]=legacy?((flags<<28)|0xc00000b):8;
            saved[16]=legacy?3:((flags<<28)|0xd3);
            for(unsigned fast=0;fast<2;fast++){
                native_enabled=fast;arm.event=0;pccache=~0u;
                memcpy(arm.reg,saved,sizeof saved);arm_exec();
                if(!fast)memcpy(ref,arm.reg,sizeof ref);
                else if(memcmp(arm.reg,ref,sizeof ref))return 81;
            }
            runs++;
        }
        /* Re-check the live words after changes. No speculative read or
         * register update at a slice/page boundary or on a tagged page. */
        memcpy(arm.reg,saved,sizeof saved);
        if(palette_merge(rom[0],198))return 82;
        rom[2]^=1;
        if(palette_merge(rom[0],0))return 83;
        rom[2]^=1;
        vraddrl[page]=1;
        if(palette_merge(rom[0],0) || memcmp(saved,arm.reg,sizeof saved))return 84;
        vraddrl[page]=(uintptr_t)table-start;
        if(!palette_merge(rom[0],197))return 85;
        arm.reg[15]=saved[15]+4088;
        if(palette_merge(rom[0],0))return 86;
        for(unsigned byte=0;byte<2;byte++)for(unsigned up=0;up<2;up++)
        for(unsigned pred=0;pred<3;pred++){
            uint32_t w=((pred==2?14u:pred)<<28)|0x05312004|(byte<<22)|(up<<23);
            Loop b;
            b.count=decode_loop(&b,&w,1);
            if(b.count!=1)return 87;
#ifdef __riscos__
            static NativeLoop tmp;
            LoopFn fn=compile_loop(&b,&tmp);
            if(!fn)return 88;
#endif
            for(unsigned miss=0;miss<3;miss++){
                saved[1]=start+32+(miss==1);
                vraddrl[page]=miss==2?1:(uintptr_t)table-start;
                memcpy(arm.reg,saved,sizeof saved);
                unsigned done=run_decoded(&b);
                int taken=pred!=1; /* initial Z is set */
                int fault=taken && (miss==2 || (miss==1 && !byte));
                if(done!=!fault)return 89;
                unsigned a=saved[1]+(up?4:-4);
                uint32_t expected=saved[2];
                if(taken && !fault)expected=byte?((uint8_t*)table)[a-start]:table[(a-start)/4];
                if(arm.reg[1]!=(taken && !fault?a:saved[1]) || arm.reg[2]!=expected)return 90;
#ifdef __riscos__
                memcpy(ref,arm.reg,sizeof ref);memcpy(arm.reg,saved,sizeof saved);
                if(fn(arm.reg,vraddrl,vwaddrl,b.code_page)!=done ||
                   memcmp(arm.reg,ref,sizeof ref))return 91;
#endif
                loads++;
            }
        }
        uint32_t repeat[]={0xe5b12004,0xe3520000,0x1afffffc};
        Loop b;
        if(decode_loop(&b,repeat,3)!=2 || b.stable)return 92;
        vraddrl[page]=old;
    }
    printf("PASS %u palette merges and %u indexed loads\n",runs,loads);
    return 0;
}
