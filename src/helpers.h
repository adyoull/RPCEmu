/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "lanes.h"
static unsigned char helper_stack[LANES][256*1024] __attribute__((aligned(64)));
static unsigned guest_mask;
static unsigned current_mask(void){
    _kernel_swi_regs r={{0}};
    if(_kernel_swi(chunk+25,&r,&r) || r.r[0]<1 || r.r[0]>3)return 0;
    return 1u<<r.r[0];
}
static void lane_wake(Lane *p){
    _kernel_swi_regs r={{(int)&p->state,1}};
    _kernel_swi(chunk+4,&r,&r);
}
static void lane_signal(Lane *p,unsigned value){
    signal_word(&p->state,value);
    lane_wake(p);
}
static void lane_wait(Lane *p,unsigned expected){
    _kernel_swi_regs r={{(int)&p->state,expected,0,0}};
    _kernel_swi(chunk+3,&r,&r);
}
static void lane_join(unsigned i){
    Lane *p=&rpc_pool.lane[i];
    /* A small video band may finish while the guest draws its half.
     * Keep the existing blocking wait for any longer operation. */
    for(unsigned n=0;n<16;n++)if(observe(&p->state)==LANE_IDLE)return;
    if(lane_request_join(p))
        while(observe(&p->state)==LANE_JOIN)lane_wait(p,LANE_JOIN);
}
static int lane_submit(unsigned i,LaneWork work){
    Lane *p=&rpc_pool.lane[i];
    if(!p->handle || observe(&p->state))return 0;
    p->work=work;
    lane_signal(p,LANE_RUN);
    return 1;
}
extern unsigned helper_entry(unsigned);
__asm__(".text\n.align 2\n.global helper_entry\nhelper_entry:\n"
        "sub sl,sp,#262144\nadd sl,sl,#4096\nmov fp,#0\nb rpc_helper\n");
unsigned rpc_helper(unsigned index){
    Lane *p=&rpc_pool.lane[index];
    for(;;){
        unsigned state=observe(&p->state);
        if(!state){lane_wait(p,0);continue;}
        if(state!=LANE_RUN && state!=LANE_JOIN)return 0;
        p->work();
        __atomic_fetch_or(&p->cores,current_mask(),__ATOMIC_RELAXED);
        __atomic_fetch_add(&p->tasks,1,__ATOMIC_RELAXED);
        if(lane_complete(p))lane_wake(p);
    }
}
static void helpers_start(void){
    static const char *names[]={"RPCEmu JIT","RPCEmu VIDC"};
    rpc_pool.submit=lane_submit;
    rpc_pool.join=lane_join;
    for(unsigned i=0;i<LANES && i+1<(unsigned)worker_count;i++){
        unsigned char *base=helper_stack[i];
        for(unsigned j=0;j<sizeof helper_stack[i];j+=4096)
            ((volatile unsigned char *)base)[j]=42;
        Lane *p=&rpc_pool.lane[i];
        memset(p,0,sizeof *p);
        _kernel_swi_regs r={{(int)helper_entry,i,(int)(base+sizeof helper_stack[i]),
                             2,0,0,(int)names[i]}};
        if(!_kernel_swi(chunk+CREATE,&r,&r))p->handle=r.r[0];
        record("MWC %s handle=%u",names[i],p->handle);
    }
}
static void helpers_stop(void){
    /* MWC_TaskExit is the final barrier, including on a worker fault. */
    for(unsigned i=0;i<LANES;i++){
        Lane *p=&rpc_pool.lane[i];
        if(p->handle && !observe(&p->state))lane_signal(p,LANE_STOP);
    }
}
static int helper_failed(void){
    for(unsigned i=0;i<LANES;i++){
        Lane *p=&rpc_pool.lane[i];
        if(p->handle){
            _kernel_swi_regs r={{p->handle}};
            if(_kernel_swi(chunk+INFO,&r,&r) || (r.r[0]>=3 && r.r[0]<=5))return 1;
        }
    }
    return 0;
}
