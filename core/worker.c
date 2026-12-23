/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <pthread.h>
#include "worker.h"
#include "queue.h"
#include "provider.h"

#ifdef __riscos__
#ifndef SHARED_ARMV7
#error A coherent ARMv7 queue is required
#endif
extern int pthread_attr_setmwc_np(pthread_attr_t *,int);
extern int __ul_mwc_aux_self(void);
#endif
typedef char depth_check[(int)DEPTH==(int)BLOCK_COUNT ? 1:-1];
typedef struct {cursor value; uint32_t padding[15];} Line;
static struct {
    Queue requests,replies;
    Line stop,progress,done,worker;
    uint32_t block[BLOCK_COUNT][BLOCK_WORDS];
} shared __attribute__((aligned(64)));
static pthread_t thread;
static enum RunState state;
static uint32_t generation,checked,completed;
static int cancelled;
static uint32_t seed(uint32_t id,uint32_t offset) {
    return 0x7639145bu ^ (id*0x937ba9u) ^ (offset*0x87654321u);
}
/* Use a reversible permutation on each shared word so every cache line
   must travel to the worker and back. No clock, Wimp or libc in this loop. */
static uint32_t transformed(uint32_t x,uint32_t id) {
    x^=id;
    for(unsigned i=0;i<8;i++) {
        x=(x<<7)|(x>>25);
        x=x*1664525u+1013904223u;
    }
    return x;
}
static void *worker(void *unused) {
    (void)unused;
#ifdef __riscos__
    if(!__ul_mwc_aux_self()) {
        publish(&shared.done.value,1);
        return NULL;
    }
#endif
    publish(&shared.worker.value,1);
    for(unsigned i=0;i<BLOCK_COUNT;i++) {
        Packet p;
        if(acquire(&shared.stop.value))break;
        if(!pop(&shared.requests,&p))break;
        /* A packet never determines an address or transfer length. */
        for(unsigned j=0;j<BLOCK_WORDS;j++)
            shared.block[i][j]=transformed(shared.block[i][j],p.id);
        if(!push(&shared.replies,compute(p)))break;
        publish(&shared.progress.value,i+1);
        if(p.op==STOP)break;
    }
    publish(&shared.done.value,1);
    return NULL;
}
static uint32_t id_for(unsigned i){return generation*BLOCK_COUNT+i;}
uint32_t batch_progress(void){return acquire(&shared.progress.value);}
uint32_t batch_generation(void){return generation;}
void cancel_batch(void) {
    if(state==BUSY) {
        cancelled=1;
        publish(&shared.stop.value,1);
    }
}
enum RunState launch_batch(void) {
    if(state!=IDLE && state!=PASSED && state!=CANCELLED)return state;
#ifdef __riscos__
    _kernel_swi_regs r;
    if(!discover_mwc(&r) || __ul_mwc_aux_self())return state=FALLBACK;
#endif
    generation++;
    checked=completed=0;
    cancelled=0;
    publish(&shared.stop.value,0);
    publish(&shared.progress.value,0);
    publish(&shared.done.value,0);
    publish(&shared.worker.value,0);
    for(unsigned i=0;i<BLOCK_COUNT;i++) {
        uint32_t id=id_for(i);
        for(unsigned j=0;j<BLOCK_WORDS;j++)shared.block[i][j]=seed(id,j);
        if(!push(&shared.requests,request(id,i+1==BLOCK_COUNT?STOP:WORK)))
            return state=FAILED;
    }
    pthread_attr_t a;
    if(pthread_attr_init(&a))return state=FAILED;
    int error=pthread_attr_setstacksize(&a,256u*1024u);
#ifdef __riscos__
    if(!error)error=pthread_attr_setmwc_np(&a,1);
#endif
    if(!error)error=pthread_create(&thread,&a,worker,NULL);
    pthread_attr_destroy(&a);
    return state=error?FAILED:BUSY;
}
enum RunState poll_batch(void) {
    if(state==BUSY) {
        if(!acquire(&shared.done.value))return BUSY;
        if(pthread_join(thread,NULL))return state=RETAIN;
        if(!acquire(&shared.worker.value))return state=FALLBACK;
        completed=batch_progress();
        if(completed>BLOCK_COUNT || (!cancelled && completed!=BLOCK_COUNT))
            return state=FAILED;
        state=VERIFYING;
    }
    if(state!=VERIFYING)return state;
    Packet p;
    for(unsigned n=0;n<8 && checked<BLOCK_COUNT;n++,checked++) {
        uint32_t id=id_for(checked);
        int last=checked+1==BLOCK_COUNT;
        if(checked<completed) {
            if(!pop(&shared.replies,&p) || !verify(p,id,last))return state=FAILED;
        } else {
            Packet orig=request(id,last?STOP:WORK);
            if(!pop(&shared.requests,&p) || p.id!=id || p.op!=orig.op ||
               p.data!=orig.data || p.check!=orig.check)return state=FAILED;
        }
        for(unsigned j=0;j<BLOCK_WORDS;j++) {
            uint32_t v=seed(id,j);
            if(checked<completed)v=transformed(v,id);
            if(shared.block[checked][j]!=v)return state=FAILED;
        }
    }
    if(checked<BLOCK_COUNT)return VERIFYING;
    if(pop(&shared.requests,&p)||pop(&shared.replies,&p))return state=FAILED;
    return state=cancelled?CANCELLED:PASSED;
}
