/* SPDX-License-Identifier: GPL-2.0-or-later
 * Optional standalone MWC proof. Explicit opt-in, no hardware pokes.
 * One bounded batch per pthread. Local fallback cannot pass as MWC. */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "queue.h"
#include "provider.h"
#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
#ifndef SHARED_ARMV7
#error Enable the coherent ARMv7 queue for MWC
#endif
/* Extensions in adyoull UnixLib v5.0.3.14, not standard POSIX. */
extern int pthread_attr_setmwc_np(pthread_attr_t *,int);
extern int __ul_mwc_aux_self(void);
#endif

static struct {
    Queue work,done;
    cursor progress;
    cursor worker;
} shared __attribute__((aligned(64)));

static void *process(void *unused) {
    (void)unused;
#ifdef __riscos__
    if(!__ul_mwc_aux_self()) return NULL;
#endif
    publish(&shared.worker,1);
    for(unsigned i=0;i<DEPTH;i++) {
        Packet p;
        if(!pop(&shared.work,&p))break;
        Packet reply=compute(p);
        if(!push(&shared.done,reply))break;
        publish(&shared.progress,i+1);
        if(p.op==STOP)break;
    }
    return NULL;
}

static int roundtrip(unsigned round) {
    pthread_attr_t a;
    pthread_t thread;
    if(pthread_attr_init(&a))return 1;
    int err=pthread_attr_setstacksize(&a,256u*1024u);
#ifdef __riscos__
    if(!err)err=pthread_attr_setmwc_np(&a,1);
#endif
    publish(&shared.progress,0);
    publish(&shared.worker,0);
    unsigned count=1+(round%DEPTH);
    for(unsigned i=0;i<count;i++)
        if(!push(&shared.work,request(round*DEPTH+i,i+1==count?STOP:WORK)))err=1;
    if(!err)err=pthread_create(&thread,&a,process,NULL);
    pthread_attr_destroy(&a);
    if(err){printf("Create failed %d\n",err);return 1;}
    /* No pending request can block the worker. The sole producer submitted
       the entire batch before launch and the result ring has room for all. */
    if(pthread_join(thread,NULL)) {
        fputs("Join failed. State unknown, cannot recycle the buffers.\n",stderr);
        return 1;
    }
    if(!acquire(&shared.worker)){
        puts("INCONCLUSIVE: runtime did not assign an MWC worker.");
        return 2;
    }
    Packet p;
    if(acquire(&shared.progress)!=count)return 1;
    for(unsigned i=0;i<count;i++)
        if(!pop(&shared.done,&p)||!verify(p,round*DEPTH+i,i+1==count))return 1;
    if(pop(&shared.work,&p)||pop(&shared.done,&p))return 1;
    return 0;
}

int main(int argc,char **argv) {
#ifdef __riscos__
    _kernel_swi_regs r;
    if(!discover_mwc(&r)) {
        puts("SKIP: no compatible MWC provider.");return 2;
    }
    printf("MWC version %d, ABI level %d, %d advertised workers\n",r.r[0],r.r[8],r.r[1]);
    if(argc!=2 || strcmp(argv[1],"-test")){
        puts("Discovery only. No worker requested.");return 0;
    }
    if(__ul_mwc_aux_self()){puts("Run from the primary task.");return 2;}
    puts("MWC opt-in test");
#else
    (void)argc;(void)argv;
    puts("Host pthread protocol test only. No MWC evidence.");
#endif
    clock_t began=clock();
    for(unsigned i=0;i<100;i++){
        int result=roundtrip(i);
        if(result){printf("Stopped at batch %u\n",i+1);return result;}
        if((i+1)%10==0)printf("%u/100 joined, integrity OK\n",i+1);
    }
    printf("100 batches verified. Clock ticks %lu at %lu/s\n",
           (unsigned long)(clock()-began),(unsigned long)CLOCKS_PER_SEC);
    return 0;
}
