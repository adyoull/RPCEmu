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
#include "../src/lanes.h"
static Lane test_lane;
static unsigned payload;
static void *complete_jobs(void *unused){
    (void)unused;
    for(unsigned i=0;i<20000;i++){
        while(observe(&test_lane.state)==LANE_IDLE)sched_yield();
        assert(payload==i);
        payload=i+1;
        if(lane_complete(&test_lane))wake_peer();
    }
    return NULL;
}
static void check_completion(void){
    pthread_t worker;
    assert(!pthread_create(&worker,NULL,complete_jobs,NULL));
    for(unsigned i=0;i<20000;i++){
        signal_word(&test_lane.state,LANE_RUN);
        if((i&1) && lane_request_join(&test_lane)){
            pthread_mutex_lock(&lock);
            while(observe(&test_lane.state)==LANE_JOIN)
                pthread_cond_wait(&changed,&lock);
            pthread_mutex_unlock(&lock);
        }else while(observe(&test_lane.state)!=LANE_IDLE)sched_yield();
        assert(payload==i+1);
    }
    assert(!pthread_join(worker,NULL));
    puts("PASS 20000 worker completions with and without waiting");
}
int main(void){
    check_completion();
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
