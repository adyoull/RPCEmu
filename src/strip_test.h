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
#ifdef __riscos__
    /* Two adjacent full spans, with dead arithmetic, a redundant store,
     * an observable read-after-write and a live flag across the join. */
    for(unsigned i=0;i<200;i+=10){
        const uint32_t group[]={0xe5942000,0xe2822001,0xe5842000,0xe5943000,
            0xe5842000,0xe2833003,0xe5843000,0x12855001,0xe2566001,0xe5941000};
        memcpy(code+i,group,sizeof group);
    }
    for(unsigned mode=0;mode<2;mode++){
        updatemode(mode?3:0x13);
        Loop *a=loop_lookup(code,addr),*b=loop_lookup(code+100,addr+400);
        NativeLoop *x=emitted+(a-loops),*y=emitted+(b-loops);
        emit_block(a,x);emit_block(b,y);
        if(!x->fn || !y->fn || x->linked!=2 || y->linked!=2)return 106;
        arm.reg[4]=addr+512;
        if(run_pair(a,b))return 107;
        for(unsigned i=0;i<128;i++){
            uint32_t seed[17],want[17];
            arm.reg[4]=addr+1024;arm.reg[6]=i;
            *pcpsr=(*pcpsr&0x0fffffffu)|(i<<28);
            memcpy(seed,arm.reg,sizeof seed);
            code[256]=i;
            if(straight_run(a,x)!=100 || straight_run(b,y)!=100 || code[256]!=i+80)return 108;
            memcpy(want,arm.reg,sizeof want);
            memcpy(arm.reg,seed,sizeof seed);
            code[256]=i;
            if(!run_pair(a,b) || code[256]!=i+80 ||
               memcmp(arm.reg,want,sizeof want))return 109;
        }
        code[107]^=1;
        if(loop_lookup(code+100,addr+400)!=b || y->fn || run_pair(a,b))return 110;
        code[107]^=1;
        x->fn=NULL;
    }
    puts("PASS 256 direct A32 links, overlap rejection and eviction");
#endif
    vraddrl[page]=r;vwaddrl[page]=w;
    native_enabled=before;
    memcpy(arm.reg,initial,sizeof initial);
    puts("PASS long blocks, predicated multiply and code-alias guard");
    return 0;
}
