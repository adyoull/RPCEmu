/* SPDX-License-Identifier: GPL-2.0-or-later
 * One outstanding command. PARKED gives all devices to the Wimp.
 * In HOST_CALL the worker is suspended inside exactly one host operation.
 * Only the worker publishes PARKED/HOST_CALL, only core 0 publishes RUN.
 * The pollword is a wakeup hint. State is the synchronisation point. */
#ifndef RPC_EXCHANGE_H
#define RPC_EXCHANGE_H
#include <stdint.h>
enum Phase { PARKED, RUN_GUEST, HOST_CALL, FINISH };
typedef struct {
    volatile unsigned phase;
    volatile unsigned stop;
    volatile unsigned *pollword;
    uint64_t limit;
    void (*call)(void *);
    void *argument;
} Exchange;
static Exchange job;
static void wake_peer(void);
static void wait_worker(unsigned);
static int wait_primary(void);
static void serve_host(void (*)(void *),void *);
static inline unsigned observe(volatile unsigned *p){
    return __atomic_load_n(p,__ATOMIC_ACQUIRE);
}
static inline void signal_word(volatile unsigned *p,unsigned n){
    __atomic_store_n(p,n,__ATOMIC_RELEASE);
}
static void change_phase(unsigned phase){
    signal_word(&job.phase,phase);
    wake_peer();
}
static void request_host(void (*fn)(void *),void *arg){
    job.call=fn;job.argument=arg;
    change_phase(HOST_CALL);
    signal_word(job.pollword,1);
    while(observe(&job.phase)==HOST_CALL)wait_worker(HOST_CALL);
}
static unsigned guest_thread(void){
    for(;;){
        unsigned state=observe(&job.phase);
        if(state==FINISH)return 0;
        if(state==PARKED){wait_worker(PARKED);continue;}
        if(state!=RUN_GUEST)return 1;
        rpc_dispatch=request_host;
        do {
            run_quantum();
        }while(executed<job.limit && !observe(&job.stop));
        rpc_dispatch=NULL;
        change_phase(PARKED);
    }
}
static void start_slice(uint64_t limit){
    job.limit=limit;
    signal_word(&job.stop,0);
    signal_word(job.pollword,0);
    change_phase(RUN_GUEST);
}
/* After Wimp_PollIdle, service any in-flight host operation and let
 * the current 2,000-slot quantum finish before handling the event. */
static int park_guest(void){
    signal_word(&job.stop,1);
    for(;;){
        unsigned phase=observe(&job.phase);
        if(phase==PARKED){signal_word(job.pollword,0);return 1;}
        if(phase==HOST_CALL){
            rpc_dispatch=NULL;
            serve_host(job.call,job.argument);
            rpc_dispatch=request_host;
            change_phase(RUN_GUEST);
        }else if(phase!=RUN_GUEST || !wait_primary())return 0;
    }
}
#endif
