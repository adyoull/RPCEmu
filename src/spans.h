/* SPDX-License-Identifier: GPL-2.0-or-later
 * Two common forms of an active-edge list scan. These are instruction
 * patterns, independent of the ROM and its load address. Compare every
 * word on entry and complete only whole ten-slot iterations. */
static inline uint32_t *span_pointer(uint32_t a,int store,uintptr_t code){
    uintptr_t base=(store?vwaddrl:vraddrl)[a>>12];
    if((a&3) || (base&(store?3:1)))return NULL;
    uintptr_t p=base+a;
    if(store && p-code<4096)return NULL;
    return (uint32_t *)p;
}
static unsigned edge_scan(const uint32_t *p,uint32_t pc,unsigned budget){
    static const uint32_t tests[][10]={
        {0xe53b8004,0xe518e00c,0xe151000e,0xa5298004,0xb59ce0c0,
         0xb58c80c0,0xb5988000,0xb588e000,0xe15b000a,0x8afffff5},
        {0xe53b8004,0xe518e010,0xe31e0002,0x05298004,0x159ce0c0,
         0x158c80c0,0x15988000,0x1588e000,0xe15b000a,0x8afffff5}
    };
    if(budget<10 || (pc&4095)>4056 || arm.event || debugger_hook_active)return 0;
    unsigned bit=p[1]==0xe518e010;
    if(memcmp(p,tests[bit],sizeof tests[0]))return 0;
    unsigned used=0;
    uintptr_t code=(uintptr_t)p-(pc&4095);
    uint32_t *r=arm.reg;
    while(used+10<=budget){
        uint32_t b=r[11]-4;
        uint32_t *item=span_pointer(b,0,code);
        if(!item)break;
        uint32_t edge=*item;
        uint32_t *prop=span_pointer(edge-(bit?16:12),0,code);
        if(!prop)break;
        uint32_t value=*prop;
        if(bit?!(value&2):((int32_t)r[1]>=(int32_t)value)){
            uint32_t *out=span_pointer(r[9]-4,1,code);
            if(!out)break;
            *out=edge;r[9]-=4;
        }else{
            uint32_t head=r[12]+192;
            uint32_t *old=span_pointer(head,0,code);
            uint32_t *out=span_pointer(head,1,code);
            uint32_t *link=span_pointer(edge,0,code);
            if(!old || !out || !link)break;
            /* The link load follows the head update even on aliases.
             * Validate the final pointer before committing either store. */
            uint32_t next=link==out?edge:*link;
            uint32_t *tail=span_pointer(next,1,code);
            if(!tail)break;
            value=*old;*out=edge;edge=next;*tail=value;
        }
        r[11]=b;r[8]=edge;r[14]=value;
        arm_flags_sub(b,r[10],b-r[10]);
        used+=10;
        if(b<=r[10]){
            r[15]=((pc+44)&arm.r15_mask)|(r[15]&~arm.r15_mask);
            break;
        }
    }
    return used;
}

#ifdef RPCEMU_NEON_SWITCH
#include "vidc20.h"
extern void rpc_shift7(const uint32_t *,uint32_t *,unsigned,unsigned);
extern void rpc_mask4(uint32_t *,const uint32_t *,const uint32_t *,unsigned);
#endif
/* Seven-word unaligned rectangle shifter. The preceding word is carried
 * in LR. All loads precede stores in each group, including overlapping
 * source and destination. Only use the low byte of each shift count. */
static unsigned shifted_copy(const uint32_t *p,uint32_t pc,unsigned budget){
    static const uint32_t sequence[]={
        0xe1a0533e,0xe8b04fc0,0xe1855416,0xe1a06336,0xe1866417,0xe1a07337,
        0xe1877418,0xe1a08338,0xe1888419,0xe1a09339,0xe189941a,0xe1a0a33a,
        0xe18aa41b,0xe1a0b33b,0xe18bb41e,0xe8a10fe0,0xe2522007,0x2affffed
    };
    if(budget<18 || (pc&4095)>4096-sizeof sequence || arm.event ||
       debugger_hook_active || memcmp(p,sequence,sizeof sequence))return 0;
    unsigned used=0,rs=arm.reg[3]&255,ls=arm.reg[4]&255;
    if(rs>31 || ls>31)return 0;
    uintptr_t code=(uintptr_t)p-(pc&4095);
#ifdef RPCEMU_NEON_SWITCH
    int neon=vidc_using_neon();
#endif
    while(used+18<=budget){
        uint32_t src=arm.reg[0],dst=arm.reg[1],left=arm.reg[2];
        if((src&4095)>4068 || (dst&4095)>4068)break;
        uint32_t *in=span_pointer(src,0,code),*out=span_pointer(dst,1,code);
        if(!in || !out)break;
        uint32_t words[8];
        words[0]=arm.reg[14];memcpy(words+1,in,28);
#ifdef RPCEMU_NEON_SWITCH
        if(neon)rpc_shift7(words,arm.reg+5,rs,ls);
        else
#endif
        for(unsigned i=0;i<7;i++)arm.reg[5+i]=(words[i]>>rs)|(words[i+1]<<ls);
        memcpy(out,arm.reg+5,28);
        arm.reg[0]+=28;arm.reg[1]+=28;arm.reg[14]=words[7];
        arm.reg[2]=left-7;arm_flags_sub(left,7,left-7);
        used+=18;
        if(left<7){
            arm.reg[15]=((pc+76)&arm.r15_mask)|(arm.reg[15]&~arm.r15_mask);
            break;
        }
    }
    return used;
}
/* Packed masks, without a colour look-up. Retain the ordinary guest
 * loop on overlap, non-contiguous mappings or a dirty-page trap. */
static unsigned masked_copy(const uint32_t *p,uint32_t pc,unsigned budget){
    static const uint32_t sequence[]={0xe4904004,0xe4915004,0xe5926000,
        0xe1c66005,0xe1866004,0xe4826004,0xe2533001,0x1afffff7};
    if(budget<8 || (pc&4095)>4064 || arm.event || debugger_hook_active ||
       memcmp(p,sequence,sizeof sequence))return 0;
    uint32_t *r=arm.reg,n=budget/8;
    if(r[3] && n>r[3])n=r[3];
    for(unsigned j=0;j<3;j++){
        unsigned room=(4096-(r[j]&4095))/4;
        if(n>room)n=room;
    }
    uintptr_t code=(uintptr_t)p-(pc&4095);
    uint32_t *a=span_pointer(r[0],0,code),*m=span_pointer(r[1],0,code);
    uint32_t *d=span_pointer(r[2],1,code);
    if(!n || !a || !m || !d || d!=span_pointer(r[2],0,code))return 0;
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)m,z=(uintptr_t)d;
    if(x-z<n*4 || z-x<n*4 || y-z<n*4 || z-y<n*4)return 0;
    unsigned i=0;
#ifdef RPCEMU_NEON_SWITCH
    if(n>=4 && vidc_using_neon()){i=n&~3u;rpc_mask4(d,a,m,i);}
#endif
    for(;i<n;i++)d[i]=(d[i]&~m[i])|a[i];
    r[4]=a[n-1];r[5]=m[n-1];r[6]=d[n-1];
    r[0]+=n*4;r[1]+=n*4;r[2]+=n*4;r[3]-=n;
    arm_flags_sub(r[3]+1,1,r[3]);
    if(!r[3])r[15]=((pc+36)&arm.r15_mask)|(r[15]&~arm.r15_mask);
    return n*8;
}
