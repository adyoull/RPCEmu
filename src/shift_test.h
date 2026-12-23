/* SPDX-License-Identifier: GPL-2.0-or-later
 * Compare each result with actual instruction dispatch, including the
 * arithmetic flags, post-index writeback and every byte of the test area. */
static int shifted_test(void){
    static const unsigned ops[]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,17,19,21,23,24,25,26,27,28,29,30,31};
    static const unsigned rejected[]={0xe1a01062,0xe1a01f13,0xe081208f,
        0xe6d22002,0xe6d12002,0xe7d12063,0xe7d12013,0xe791210f};
    unsigned trials=0;
    static uint32_t data[1024],expect[32];
    uint32_t initial[17],ref[17];
    unsigned start=0x370000,page=start>>12;
    Loop b;
    native_enabled=1;
    for(unsigned j=0;j<sizeof rejected/sizeof *rejected;j++)
        if(decode_loop(&b,rejected+j,1))return 70;
    for(unsigned legacy=0;legacy<2;legacy++){
        updatemode(legacy?3:0x13);
        uintptr_t r=vraddrl[page],w=vwaddrl[page];
        vraddrl[page]=vwaddrl[page]=(uintptr_t)data-start;
        for(unsigned j=0;j<44;j++){
            for(unsigned mode=0;mode<4;mode++)for(unsigned k=0;k<(j<28?6:4);k++){
                unsigned bits=(unsigned[]){0,1,7,31,1,1}[k];
                if(mode==3 && !bits)continue;
                unsigned shift=(bits<<7)|(mode<<5)|3;
                if(k==4)shift=0x413|(mode<<5); /* Rm=r3, Rs=r4 */
                if(k==5)shift=0x02000081|(mode<<8);
                unsigned cond=k==2?2:14,word=(cond<<28)|shift;
                if(j<28){
                    unsigned op=ops[j];
                    word|=op<<20;
                    if(!unary_op(op))word|=1<<16;
                    if(op<17 || op>23)word|=2<<12;
                }else{
                    unsigned t=j-28;
                    word|=0x06012000|((t&1)<<20)|((t&2)<<21)|((t&4)<<20)|((t&8)<<21);
                }
                rom[0]=word;rom[1]=0xeafffffe;
                native_enabled=1;
                b.count=decode_loop(&b,rom,1);
                b.code_page=(uintptr_t)rom;
                if(b.count!=1)return 71;
#ifdef __riscos__
                static NativeLoop tmp;
                LoopFn fn=compile_loop(&b,&tmp);
                if(!fn)return 72;
                LoopFn linked=NULL;
                static NativeLoop second;
                if(j<28){
                    b.branch=15;b.delta=0;b.stable=0;
                    linked=compile_resident(&b,&second);
                    if(!linked)return 73;
                }
#endif
                for(unsigned flags=0;flags<16;flags++){
                    for(unsigned i=0;i<17;i++)initial[i]=0x8371be3bu*(i+flags+1);
                    initial[15]=legacy?((flags<<28)|0xc00000b):8;
                    initial[16]=legacy?3:((flags<<28)|0xd3);
                    if(k==4)initial[4]=(unsigned[]){0,1,2,7,16,30,31,32,33,63,64,127,128,255,256,257}[flags];
                    if(j>=28){
                        initial[1]=start+64;
                        initial[3]=mode==0?(bits>3?0:4):bits<29?(4u<<bits):0;
                    }
                    for(unsigned pass=0;pass<4;pass++){
#ifndef __riscos__
                        if(pass>1)break;
#endif
                        for(unsigned i=0;i<32;i++)data[i]=i*0x73234216u+flags;
                        memcpy(arm.reg,initial,sizeof initial);
                        if(!pass){
                            native_enabled=0;pccache=~0u;arm.event=0;arm_exec();
                            memcpy(ref,arm.reg,sizeof ref);ref[15]-=4;
                            memcpy(expect,data,sizeof expect);
                            continue;
                        }
                        native_enabled=1;
                        if(pass==1){
                            if(run_decoded(&b)!=1)return 74;
                        }
#ifdef __riscos__
                        else if(pass==2){
                            if((fn(arm.reg,vraddrl,vwaddrl,b.code_page)&127)!=1)return 75;
                        }else if(linked){
                            if(linked(arm.reg,NULL,NULL,1)!=129)return 76;
                        }else break;
#endif
                        if(memcmp(ref,arm.reg,sizeof ref) || memcmp(data,expect,sizeof expect)){
                            printf("shift mismatch %08x legacy=%u flags=%u pass=%u\n",word,legacy,flags,pass);
                            return 77;
                        }
                    }
                    trials++;
                }
            }
        }
        vraddrl[page]=r;vwaddrl[page]=w;
    }
    printf("PASS %u shifted operands and 8 rejected formats\n",trials);
    return 0;
}
