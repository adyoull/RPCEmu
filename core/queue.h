/* SPDX-License-Identifier: GPL-2.0-or-later
 * Single producer, single consumer. Each cursor has one writer. Never put
 * pointers in a packet. Caller keeps memory mapped until both ends stop.
 * Portable builds use C11 atomics. GCCSDK classic local tests have no
 * second thread. ARMv7 shared builds need coherent normal memory. */
#ifndef CORE_QUEUE_H
#define CORE_QUEUE_H
#include <stdint.h>
#if defined(__riscos__)
typedef volatile uint32_t cursor;
static inline void fence(void) {
#ifdef SHARED_ARMV7
    __asm__ volatile("dmb ish":::"memory");
#else
    __asm__ volatile("":::"memory");
#endif
}
static inline uint32_t acquire(cursor *p){uint32_t n=*p;fence();return n;}
static inline void publish(cursor *p,uint32_t n){fence();*p=n;}
#else
#include <stdatomic.h>
typedef _Atomic uint32_t cursor;
static inline uint32_t acquire(cursor *p){return atomic_load_explicit(p,memory_order_acquire);}
static inline void publish(cursor *p,uint32_t n){atomic_store_explicit(p,n,memory_order_release);}
#endif
enum { DEPTH=64, WORK=1, STOP=2, DONE=3, STOPPED=4 };
typedef struct {uint32_t id, op, data, check;} Packet;
typedef struct {
    cursor head; uint32_t pad1[15];
    cursor tail; uint32_t pad2[15];
    Packet entries[DEPTH];
} Queue;
typedef char layout_assert[(sizeof(Queue)==1152 && sizeof(Packet)==16)?1:-1];
static inline int push(Queue *q,Packet p) {
    uint32_t h=acquire(&q->head);
    if(h-acquire(&q->tail)>=DEPTH)return 0;
    q->entries[h&(DEPTH-1)]=p; publish(&q->head,h+1); return 1;
}
static inline int pop(Queue *q,Packet *p) {
    uint32_t t=acquire(&q->tail);
    if(acquire(&q->head)==t)return 0;
    *p=q->entries[t&(DEPTH-1)]; publish(&q->tail,t+1);return 1;
}
static inline uint32_t calculate(uint32_t n) {
    for(unsigned j=0;j<32;j++) n=n*1664525u+1013904223u;
    return n;
}
static inline Packet request(uint32_t i,uint32_t op) {
    uint32_t v=0x36bdf13u*i;
    Packet p={i,op,v,~v};return p;
}
static inline Packet compute(Packet p) {
    uint32_t v=calculate(p.data);
    Packet a={p.id,p.op==STOP?STOPPED:DONE,v,~v};
    if(p.check!=~p.data || (p.op!=WORK && p.op!=STOP))a.op=0;
    return a;
}
static inline int verify(Packet p,uint32_t i,int last) {
    return p.id==i && p.op==(last?STOPPED:DONE) && p.check==~p.data &&
           p.data==calculate(request(i,WORK).data);
}
#endif
