/* SPDX-License-Identifier: GPL-2.0-or-later
 * One bounded RPCEmu job. No competing UnixLib pthreads in this tool.
 * The parent keeps ownership of FileSwitch, Wimp and all reporting. */
#include "../core/provider.h"
enum { CREATE=1, INFO=6, RELEASE=7, TASK_EXIT=11, SET_FAULT_WORD=13,
       READ_THREAD=18, SET_FORWARD_WORD=24 };
static int chunk,worker_count,active_thread;
static unsigned mwc_build,mwc_level;
static int unavailable;
/* Persistent, aligned task memory. MWC writes the handle of a failed
 * worker here. A poll word is only a wake-up hint, never a fault code. */
static volatile unsigned fault_handle;
static int watching_faults,watching_calls;
static unsigned frequency;
static unsigned char stack[256*1024] __attribute__((aligned(64)));
static unsigned times[26];
extern unsigned entry(unsigned);
static int mwc_init(void){
    _kernel_swi_regs r;
    if(!discover_mwc(&r) || r.r[8]<16 || r.r[0]<118)return 0;
    chunk=r.r[7];worker_count=r.r[1];frequency=r.r[2];
    mwc_build=r.r[0];mwc_level=r.r[8];unavailable=0;
    for(unsigned i=0;i<sizeof stack;i+=4096)((volatile unsigned char*)stack)[i]=42;
    record("MWC build=%d level=%d workers=%d hz=%u",r.r[0],r.r[8],worker_count,frequency);
    return 1;
}
/* Opt in on the tested interface baseline for task-local wakes. The
 * periodic checks and watchdog still cover older or limited providers. */
static inline void mwc_watch(volatile unsigned *pollword){
    if(!active_thread || !pollword || mwc_build<124 || mwc_level<17)return;
    __atomic_store_n(&fault_handle,0,__ATOMIC_RELEASE);
    _kernel_swi_regs r={{(int)&fault_handle}};
    if(_kernel_swi(chunk+SET_FAULT_WORD,&r,&r))return;
    watching_faults=1;
    r.r[0]=(int)pollword;
    watching_calls=!_kernel_swi(chunk+SET_FORWARD_WORD,&r,&r);
}
static inline unsigned mwc_fault(void){
    return watching_faults?__atomic_load_n(&fault_handle,__ATOMIC_ACQUIRE):0;
}
static void stop_workers(void){
    if(chunk){
        _kernel_swi_regs r={{0}};
        /* Unhook notifications before TaskExit and before freeing the
         * RMA poll word. Never carry a fault over to the next guest. */
        if(watching_calls)_kernel_swi(chunk+SET_FORWARD_WORD,&r,&r);
        if(watching_faults){r.r[0]=0;_kernel_swi(chunk+SET_FAULT_WORD,&r,&r);}
        r.r[0]=0;
        _kernel_swi(chunk+TASK_EXIT,&r,&r);
        active_thread=chunk=0;
        watching_calls=watching_faults=0;
        mwc_build=mwc_level=0;
    }
}
/* A SWI failure at creation leaves the guest untouched. Once a thread
 * owns the state we must join or stop it, never replay the job locally. */
enum Placement { JOB_ERROR=-1, JOB_LOCAL=0, JOB_WORKER=1 };
static int select_job(int request,unsigned param){
    if(active_thread)return JOB_ERROR;
    memset(times,0,sizeof times);
    if(!request || unavailable)return JOB_LOCAL;
    if(!chunk && !mwc_init()){
        record("Single core: no compatible MWC worker available");
        unavailable=1;
        return JOB_LOCAL;
    }
    _kernel_swi_regs r={{(int)entry,param,(int)(stack+sizeof stack),2,0,0,(int)"RPCEmu ARM"}};
    if(_kernel_swi(chunk+CREATE,&r,&r)){
        record("Single core: MWC declined thread creation");
        unavailable=1;
        return JOB_LOCAL;
    }
    active_thread=r.r[0];
    return JOB_WORKER;
}
/* 0 still running, 1 ended and verified placement, -1 fault/error */
static int poll_job(unsigned expected){
    _kernel_swi_regs r={{active_thread}};
    if(_kernel_swi(chunk+INFO,&r,&r))return -1;
    if(r.r[0]<3 || r.r[0]>5)return 0;
    __sync_synchronize();
    if(r.r[0]!=3 || (unsigned)r.r[1]!=expected){
        record("FAIL state=%d result=%08x fault=%d fsr=%x far=%x pc=%x",
                 r.r[0],r.r[1],r.r[2],r.r[3],r.r[4],r.r[5]);
        return -1;
    }
    memset(times,0,sizeof times);
    r.r[0]=active_thread;r.r[1]=(int)times;r.r[2]=sizeof times;
    if(_kernel_swi(chunk+READ_THREAD,&r,&r) || r.r[0]!=80+8*worker_count ||
       times[0]!=(unsigned)active_thread || times[3]!=3 || times[4]<1 ||
       times[4]>(unsigned)worker_count || !(times[20]|times[22]|times[24]))return -1;
    r.r[0]=active_thread;
    if(_kernel_swi(chunk+RELEASE,&r,&r))return -1;
    active_thread=0;
    return 1;
}
