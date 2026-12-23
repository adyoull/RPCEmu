/* SPDX-License-Identifier: GPL-2.0-or-later */
static int strip_test(void){
    static uint32_t code[1024] __attribute__((aligned(4096)));
    unsigned page=123,addr=page<<12;
    uintptr_t r=vraddrl[page],w=vwaddrl[page];
    vraddrl[page]=vwaddrl[page]=(uintptr_t)code-addr;
    int before=native_enabled;
    native_enabled=1;
    uint32_t initial[17];memcpy(initial,arm.reg,sizeof initial);
    for(unsigned legacy=0;legacy<2;legacy++){
        updatemode(legacy?3:0x13);
        for(unsigned cond=0;cond<=14;cond++){
            for(unsigned i=0;i<64;i+=4){
                code[i]=0xe5942000; /* ldr r2,[r4] */
                code[i+1]=(cond<<28)|0x00030291; /* mul r3,r1,r2 */
                code[i+2]=0xe2833001;
                code[i+3]=0xe5843000;
            }
            Loop b={0};
            b.count=decode_loop(&b,code,64);
            if(b.count!=64 || b.branch || b.ops[1].op!=36)return 81;
            b.code_page=(uintptr_t)code;
#ifdef __riscos__
            static NativeLoop e;
            e.fn=compile_resident(&b,&e);
            if(!e.fn || e.base!=4 || e.stores!=16 || e.muls!=16)return 82;
#endif
            for(unsigned flag=0;flag<16;flag++){
                uint32_t input[17],want[17],val=17,prev=37;
                arm.reg[1]=7;arm.reg[3]=prev;arm.reg[4]=addr+1024;
                *pcpsr=(*pcpsr&0xfffffffu)|(flag<<28);
                memcpy(input,arm.reg,sizeof input);
                for(unsigned j=0;j<16;j++){
                    prev=(flaglookup[cond][flag]?7*val:prev)+1;
                    val=prev;
                }
                code[256]=17;
                /* The portable decoder intentionally exits on a same-page store. */
                if(run_decoded(&b)!=3)return 83;
                memcpy(arm.reg,input,sizeof input);
                b.code_page=(uintptr_t)code+4096;
                if(run_decoded(&b)!=64 || code[256]!=val)return 84;
                memcpy(want,arm.reg,sizeof want);
                b.code_page=(uintptr_t)code;
#ifdef __riscos__
                memcpy(arm.reg,input,sizeof input);code[256]=17;
                if(straight_run(&b,&e)!=64 || code[256]!=val ||
                   memcmp(arm.reg,want,sizeof want))return 85;
                arm.reg[4]=addr;
                if(straight_run(&b,&e)!=3 || code[0]!=0xe5942000)return 86;
#endif
            }
        }
    }
    /* A failed first transfer must not step the PC back on re-entry. */
    uint32_t old_pc=arm.reg[15];
    arm.reg[4]=addr+1;
    if(loop_run(code,addr,200) || arm.reg[15]!=old_pc)return 88;
    code[0]=0xe0010291;
    Loop invalid={0};
    if(decode_loop(&invalid,code,1))return 87;
    vraddrl[page]=r;vwaddrl[page]=w;
    native_enabled=before;
    memcpy(arm.reg,initial,sizeof initial);
    puts("PASS long blocks, predicated multiply and code-alias guard");
    return 0;
}
