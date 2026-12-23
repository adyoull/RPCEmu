/* SPDX-License-Identifier: GPL-2.0-or-later
 * Compare the sparse ARM multiple-transfer loops with the architectural
 * register order, including a user bank and the PC stored at the end. */
#include "platform.h"
#include "arm.h"
#include "mem.h"
#undef NDEBUG
#include <assert.h>
extern void arm_store_multiple(uint32_t,uint32_t,uint32_t);
extern void arm_load_multiple(uint32_t,uint32_t,uint32_t);
extern void arm_store_multiple_s(uint32_t,uint32_t,uint32_t);
extern void arm_load_multiple_s(uint32_t,uint32_t,uint32_t);
void trace_line(const char *s){(void)s;}
void report_error(const char *s){fatal("%s",s);}
int main(int argc,char **argv){
    const unsigned base=0x1000fff0;
    assert(argc==3);
    start_machine(argv[1],NULL,32,atoi(argv[2]),30,2);
    for(unsigned user=0;user<=1;user++){
        for(unsigned list=0;list<65536;list++){
            uint32_t saved[16];
            for(unsigned i=0;i<15;i++){
                arm.reg[i]=0x121000+i;
                if(usrregs[i]!=&arm.reg[i])*usrregs[i]=0x235000+i;
                saved[i]=user?*usrregs[i]:arm.reg[i];
            }
            arm.reg[15]=0x0c001003;
            saved[15]=arm.reg[15]+arm.r15_diff;
            mem_write32(base+4*__builtin_popcount(list),0xabc);
            (user?arm_store_multiple_s:arm_store_multiple)(list,base,0);
            unsigned addr=base;
            for(unsigned i=0;i<16;i++)if(list&(1u<<i)){
                assert(mem_read32(addr)==saved[i]);addr+=4;
            }
            assert(mem_read32(addr)==0xabc);
            if(user && (list&0x8000))continue; /* exception return */
            for(unsigned i=0;i<15;i++)*(user?usrregs[i]:&arm.reg[i])=0;
            (user?arm_load_multiple_s:arm_load_multiple)(list,base,0);
            for(unsigned i=0;i<15;i++)
                assert((user?*usrregs[i]:arm.reg[i])==((list&(1u<<i))?saved[i]:0));
            if(list&0x8000)assert(arm.reg[15]==(saved[15]+4));
            assert(!(arm.event&0x40));
        }
    }
    /* If R3 is transferred after R0, older models store the updated base. */
    arm.reg[0]=1;arm.reg[3]=base;
    arm_store_multiple((1u<<21)|(3u<<16)|9,base,base+8);
    assert(mem_read32(base)==1 && mem_read32(base+4)==(arm.stm_writeback_at_end?base:base+8));
    assert(arm.reg[3]==base+8);
    return 0;
}
