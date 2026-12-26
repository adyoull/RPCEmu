/* SPDX-License-Identifier: GPL-2.0-or-later
 * Optional MWC worker, with task notifications on MWC 1.24 and later.
 * The same emulation code runs locally when the provider is absent. */
#include "handoff.h"
static unsigned host_requests;
#include "exchange.h"
static void record(const char *fmt,...){
    char text[160];va_list args;
    va_start(args,fmt);vsnprintf(text,sizeof text,fmt,args);va_end(args);
    trace_line(text);
}
#include "mwc_job.h"
#include "helpers.h"
static unsigned worker_core,worker_slices;
static int worker_fault;
static unsigned waiting_since;
static int engine_active(void){return active_thread!=0;}
/* The classic APCS uses r10 for the stack limit. MWC sets up lr. */
__asm__(".text\n.align 2\n.global entry\nentry:\n"
        "sub sl,sp,#262144\nadd sl,sl,#4096\nmov fp,#0\nb rpc_worker\n");
unsigned rpc_worker(unsigned unused){(void)unused;return guest_thread();}

static void wake_peer(void){
    _kernel_swi_regs r={{(int)&job.phase,1}};
    _kernel_swi(chunk+4,&r,&r); /* MWC_FutexWake */
}
static void wait_worker(unsigned phase){
    _kernel_swi_regs r={{(int)&job.phase,phase,0,0}};
    _kernel_swi(chunk+3,&r,&r); /* MWC_FutexWait */
}
static void serve_host(HostAction fn,void *arg){
    host_requests++;
    fn(arg);
    /* Slow host media do not count against the worker watchdog. */
    waiting_since=now();
}
static int wait_primary(void){
    if(mwc_fault())return 0;
    /* The worker often parks between the stop request and the status
     * SWI. Recheck briefly, then use the normal watchdog and futex. */
    for(unsigned i=0;i<16;i++)if(observe(&job.phase)!=RUN_GUEST)return 1;
    _kernel_swi_regs r={{active_thread}};
    if(_kernel_swi(chunk+INFO,&r,&r) || (r.r[0]>=3 && r.r[0]<=5))return 0;
    if(now()-waiting_since>500)return 0;
    r.r[0]=(int)&job.phase;r.r[1]=RUN_GUEST;r.r[2]=r.r[3]=0;
    return !_kernel_swi(chunk+21,&r,&r); /* MWC_Core0Wait, wakes on IRQ */
}
static void engine_close(void){
    /* TaskExit is also the emergency barrier on fatal errors. Never
     * reclaim a buffer or release guest memory before the thread stops. */
    if(active_thread && observe(&job.phase)==PARKED){
        change_phase(FINISH);
        unsigned mark=now();
        while(poll_job(0)==0 && now()-mark<50){}
    }
    helpers_stop();
    stop_workers();
    memset(&rpc_pool,0,sizeof rpc_pool);
    rpc_dispatch=NULL;
    if(job.pollword){
        _swix(OS_Module,_IN(0)|_IN(2),7,job.pollword);
    }
    /* A subsequent machine needs PARKED, not the previous FINISH. */
    memset(&job,0,sizeof job);
}
static int engine_start(void){
    static int registered;
    worker_core=worker_slices=host_requests=0;
    if(!mwc_init())return 0;
    unsigned *word=NULL;
    if(_swix(OS_Module,_IN(0)|_IN(3)|_OUT(2),6,4,&word)){
        stop_workers();return 0;
    }
    *word=0;job.pollword=word;
    if(!registered){
        if(atexit(engine_close)){engine_close();return 0;}
        registered=1;
    }
    if(select_job(1,0)!=JOB_WORKER){
        engine_close();return 0;
    }
    mwc_watch(job.pollword);
    helpers_start();
    return 1;
}
static int engine_poll(int *block,int *event,unsigned entered,uint64_t limit){
    /* All Wimp calls and input dispatch are on core 0. While PollIdle
     * is in progress the worker owns the frame too, so the Wimp never
     * plots a partially rendered sprite or retains a freed frame. */
    if(mwc_fault())return 0;
    start_slice(limit);
    _kernel_oserror *err=_swix(Wimp_PollIdle,_INR(0,3)|_OUT(0),
        1<<22,block,entered+1,job.pollword,event);
    waiting_since=now();
    if(mwc_fault() || !park_guest() || err || mwc_fault())return 0;
    worker_slices++;
    if(worker_slices==1 || !(worker_slices%100)){
        if(helper_failed())return 0;
        _kernel_swi_regs r={{active_thread,(int)times,sizeof times}};
        if(_kernel_swi(chunk+READ_THREAD,&r,&r) || r.r[0]!=80+8*worker_count ||
           times[0]!=(unsigned)active_thread || (times[3]>=3 && times[3]<=5))return 0;
        if(times[4]>=1 && times[4]<=(unsigned)worker_count)worker_core=times[4];
        if(worker_core)guest_mask|=1u<<worker_core;
    }
    if(*event==13)*event=0;
    return 1;
}
