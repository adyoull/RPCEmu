/* SPDX-License-Identifier: GPL-2.0-or-later
 * Follow monotonic centiseconds in unlimited modes. Interpolate within
 * a tick so polling a timer latch still works. Repay accumulated time
 * gradually, leaving room to acknowledge each IOMD interrupt. */
#ifndef RPC_CLOCK_FOLLOW_H
#define RPC_CLOCK_FOLLOW_H
#include <stdint.h>
typedef struct {
    uint64_t target;
    unsigned last;
    unsigned enabled;
} GuestClock;
static inline void clock_anchor(GuestClock *c,unsigned time,uint64_t ns,int enable){
    c->last=time;c->target=ns;c->enabled=enable;
}
static inline uint64_t clock_advance(GuestClock *c,unsigned time,uint64_t ns,unsigned slots){
    unsigned delta=time-c->last;
    c->last=time;
    /* A stall beyond a second is a suspended machine, not CPU work. */
    if(delta>100)c->target=ns;
    else c->target+=(uint64_t)delta*10000000u;
    /* Limit interpolation to one ns per slot during sustained native
     * execution. A tight wait still observes progress on the 2 MHz counter. */
    uint64_t step=slots;
    if(c->target>ns+step){
        uint64_t debt=c->target-ns;
        step=debt>2000000?2000000:debt;
    }
    return ns+step;
}
#endif
