/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#include <sched.h>
static uint64_t executed;
static unsigned host_requests,callbacks,guest_word;
static void (*rpc_dispatch)(void (*)(void *),void *);
static void run_quantum(void);
#include "../src/exchange.h"
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static void wake_peer(void){
    pthread_mutex_lock(&lock);pthread_cond_broadcast(&changed);pthread_mutex_unlock(&lock);
}
static void wait_worker(unsigned state){
    pthread_mutex_lock(&lock);
    while(observe(&job.phase)==state)pthread_cond_wait(&changed,&lock);
    pthread_mutex_unlock(&lock);
}
static int wait_primary(void){wait_worker(RUN_GUEST);return 1;}
static void serve_host(void (*fn)(void *),void *arg){host_requests++;fn(arg);}
static void service(void *arg){
    unsigned *p=arg;
    assert(!rpc_dispatch && *p==guest_word && observe(&job.phase)==HOST_CALL);
    (*p)++;callbacks++;
}
static void run_quantum(void){
    assert(rpc_dispatch && observe(&job.phase)==RUN_GUEST);
    unsigned a=guest_word;
    if(executed%3==0){
        rpc_dispatch(service,&a);
        assert(a==guest_word+1);
        guest_word=a;
        rpc_dispatch(service,&a);
        assert(a==guest_word+1);
        guest_word=a;
    }
    executed++;
}
static void *work(void *p){(void)p;assert(guest_thread()==0);return NULL;}
int main(void){
    volatile unsigned word=0;
    job.pollword=&word;
    pthread_t child;
    assert(!pthread_create(&child,NULL,work,NULL));
    for(unsigned i=0;i<10000;i++){
        uint64_t before=executed;
        start_slice(before+7);
        if(i%2)while(!observe(&word) && observe(&job.phase)!=PARKED)sched_yield();
        assert(park_guest());
        assert(!rpc_dispatch && !observe(&word));
        assert(before<executed && executed<=before+7);
        assert(guest_word==callbacks && callbacks==host_requests);
        assert(callbacks==2*((executed+2)/3));
    }
    change_phase(FINISH);
    assert(!pthread_join(child,NULL));
    puts("PASS 10000 live worker handovers, repeated host calls, ownership and shutdown");
}
