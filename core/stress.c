/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "queue.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>
static Queue req,resp;
static void *worker(void *ignored){
    (void)ignored;
    for(;;) {
        Packet p; if(!pop(&req,&p))continue;
        Packet q=compute(p);
        while(!push(&resp,q)){}
        if(q.op==STOPPED)return NULL;
    }
}
int main(void) {
    struct timespec a,b;
    clock_gettime(CLOCK_MONOTONIC,&a);
    Packet p;
    for(unsigned i=0;i<DEPTH;i++)assert(push(&req,request(i,WORK)));
    assert(!push(&req,request(99,STOP)));
    for(unsigned i=0;i<DEPTH;i++){assert(pop(&req,&p));assert(p.id==i);}
    assert(!pop(&req,&p));p.check++;assert(compute(p).op==0);
    enum { N=10000,CYCLES=100 };
    for(unsigned round=0;round<CYCLES;round++) {
        pthread_t th;
        publish(&req.head,UINT32_MAX-32);publish(&req.tail,UINT32_MAX-32);
        publish(&resp.head,UINT32_MAX-32);publish(&resp.tail,UINT32_MAX-32);
        assert(!pthread_create(&th,NULL,worker,NULL));
        unsigned sent=0,got=0;
        while(got<=N) {
            if(sent<=N && push(&req,request(sent,sent==N?STOP:WORK)))sent++;
            if(pop(&resp,&p)){assert(verify(p,got,got==N));got++;}
        }
        assert(!pthread_join(th,NULL));
        assert(!pop(&req,&p) && !pop(&resp,&p));
    }
    clock_gettime(CLOCK_MONOTONIC,&b);
    printf("%u cycles, %u replies verified, %.3f s\n",CYCLES,CYCLES*(N+1),
           b.tv_sec-a.tv_sec+(b.tv_nsec-a.tv_nsec)/1e9);
}
