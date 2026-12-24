/* SPDX-License-Identifier: GPL-2.0-or-later
 * Exercise the guest sequences through the instruction fetch path, comparing
 * all registers with normal interpretation in 26-bit and 32-bit modes. */
static int graphics_test(void){
    static uint32_t table[1024],memory[1024];
    unsigned page=0x358,start=page<<12,runs=0,prior_v4=arm.arch_v4;
    static const uint32_t edge[]={0xe3150004,0xe2255004,0x01a00002,0x11500002};
    static const uint32_t clip[]={0xe1570001,0xa1510005,0xa1560000,0xa1520004};
    static const uint32_t indexed[]={0xe7d6e00e,0xe196e0be,0xe796e10e,0xe796e00e};
    /* Forward exit and fall-through, then a back edge. Some inputs
     * die before first use, others are conditional or read-modify-write. */
    static const uint32_t split[]={0xe3a03000,0xe2111001,0x0a000001,0xe2822007,
        0xe0233002,0xe2811001,0xe2544001,0x1afffff7,0xeafffffe};
    arm.arch_v4=1;
    for(unsigned legacy=0;legacy<2;legacy++){
        updatemode(legacy?3:0x13);
        uintptr_t oldr=vraddrl[page],oldw=vwaddrl[page];
        vraddrl[page]=vwaddrl[page]=(uintptr_t)table-start;
        for(unsigned kind=0;kind<19;kind++)for(unsigned n=0;n<96;n++){
            uint32_t saved[17],ref[17];
            for(unsigned j=0;j<17;j++)saved[j]=0x9e3779b9u*(n*17+j+1);
            saved[15]=legacy?((n<<28)|0xc00000b):8;
            saved[16]=legacy?3:((n<<28)|0xd3);
            if(kind<4){
                rom[0]=indexed[kind];
                rom[1]=n&1?0xe1c77009:0xe3c770ff;
                rom[2]=0xe187700e|((n&31)<<7);rom[3]=0xeafffffe;
                saved[6]=start;
                saved[14]=kind==2?(n?1023-n:0):4092-4*n+(kind==1?2:0);
                if(n==90)rom[1]=0xe1c7700e; /* mask aliases the new colour */
                if(n==91)rom[2]^=1u<<20;  /* ORRS sets flags */
                if(n==92)rom[1]&=0x0fffffffu;
            }else if(kind<6){
                memcpy(rom,kind==4?edge:clip,sizeof edge);
                rom[4]=0xeafffffe;
                if(n&1)saved[1]=saved[7]; /* equal clipping boundary */
                if(n==91)rom[3]^=1u<<28;
                if(n==92)rom[2]^=1u<<12;
            }else if(kind<8){
                memcpy(rom,split,sizeof split);
                saved[1]=kind&1;saved[4]=60;
                if(n%4==0)rom[3]^=4; /* rewrite previously decoded code */
            }else if(kind==13 || kind==14){
                uint32_t scan[]={0xe53b8004,0xe518e00c,0xe151000e,0xa5298004,
                    0xb59ce0c0,0xb58c80c0,0xb5988000,0xb588e000,0xe15b000a,
                    0x8afffff5,0xeafffffe};
                if(kind==14){
                    scan[1]=0xe518e010;scan[2]=0xe31e0002;scan[3]=0x05298004;
                    for(unsigned i=4;i<8;i++)scan[i]^=0xa0000000u;
                }
                memcpy(rom,scan,sizeof scan);
                saved[1]=n&1?0x80000000u:10;saved[9]=start+2048;
                saved[10]=start+128;saved[11]=start+128+4*(1+n%24);
                saved[12]=start+704;
            }else if(kind==15){
                memcpy(rom,edge,sizeof edge);
                rom[4]=0x01a0f00e;rom[5]=0xe2833001;rom[6]=0xeafffffe;
                saved[14]=24;
            }else if(kind==17){
                const uint32_t shift[]={
                    0xe1a0533e,0xe8b04fc0,0xe1855416,0xe1a06336,0xe1866417,0xe1a07337,
                    0xe1877418,0xe1a08338,0xe1888419,0xe1a09339,0xe189941a,0xe1a0a33a,
                    0xe18aa41b,0xe1a0b33b,0xe18bb41e,0xe8a10fe0,0xe2522007,
                    0x2affffed,0xeafffffe};
                memcpy(rom,shift,sizeof shift);
                saved[0]=start+512;saved[1]=start+(n&1?516:2048);
                saved[2]=7+n%77;saved[3]=n%35;saved[4]=32-(n%33);
            }else if(kind==18){
                const uint32_t mask[]={0xe4904004,0xe4915004,0xe5926000,
                    0xe1c66005,0xe1866004,0xe4826004,0xe2533001,0x1afffff7,0xeafffffe};
                memcpy(rom,mask,sizeof mask);
                saved[0]=start+512;saved[1]=start+1024;
                saved[2]=start+(n%3?2048:520);saved[3]=1+n%30;
            }else if(kind==16){
                rom[0]=0xe5a12004;rom[1]=0xe5933000;rom[2]=0xe2822001;
                rom[3]=0xeafffffb;
                saved[1]=start+4;saved[3]=start+3072;
            }else if(kind==12){
                /* EQ multiply observes flags from the preceding iteration.
                 * The host's budget comparison must not leak into it. */
                rom[0]=0x00030291;rom[1]=0xe2544001;
                rom[2]=0xeafffffc;saved[4]=1+(n&3);
            }else{
                unsigned list=(unsigned[]){0xc00,0x1401,0x50a,0x3c}[kind-8];
                rom[0]=0xe8a90000u|list;rom[1]=0xe9150000u|list;
                rom[2]=0xeafffffe;
                saved[9]=start+32;
                saved[5]=start+32+arm_ldm_stm_offset(list);
            }
            for(unsigned fast=0;fast<2;fast++){
                for(unsigned j=0;j<1024;j++)table[j]=0xdef0197u*(j+n);
                if(kind==13 || kind==14){
                    for(unsigned j=0;j<24;j++){
                        table[32+j]=start+1024+j*32;
                        table[256+j*8]=start+3072+j*4;
                        table[256+j*8-(kind==13?3:4)]=(n+j)%3?2u:0u;
                    }
                }
                if(kind==16)table[768]=start+3072;
                memcpy(arm.reg,saved,sizeof saved);
                native_enabled=fast;pccache=~0u;arm.event=0;
                arm_exec();
                if(!fast){
                    memcpy(ref,arm.reg,sizeof ref);
                    memcpy(memory,table,sizeof memory);
                }else if(memcmp(ref,arm.reg,sizeof ref) || memcmp(memory,table,sizeof memory)){
                    printf("Graphics mismatch legacy=%u kind=%u n=%u\n",legacy,kind,n);
                    return 101;
                }
            }
            runs++;
        }
        /* Changing the last instruction or exhausting the dispatch budget
         * must prevent a merge, without modifying the register file. */
        uint32_t saved[17];arm.reg[15]=legacy?0xc00000b:8;
        memcpy(saved,arm.reg,sizeof saved);
        memcpy(rom,edge,sizeof edge);
        if(draw_edge(rom[0],197))return 102;
        rom[3]^=1;
        if(draw_edge(rom[0],0))return 103;
        memcpy(rom,clip,sizeof clip);
        if(draw_clip(rom[0],197))return 104;
        rom[3]^=1u<<28;
        if(draw_clip(rom[0],0) || memcmp(saved,arm.reg,sizeof saved))return 105;
        vraddrl[page]=oldr;vwaddrl[page]=oldw;
    }
    arm.arch_v4=prior_v4;
    printf("PASS %u graphics, short transfers and branch chains\n",runs);
    return 0;
}
