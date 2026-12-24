/* SPDX-License-Identifier: GPL-2.0-or-later
 * One producer (the guest) per lane. A published job owns its payload
 * until IDLE is observed with acquire semantics. Only core 0 creates
 * threads and handles their lifetime, just as for the ARM worker. */
#ifndef RPC_LANES_H
#define RPC_LANES_H
typedef void (*LaneWork)(void);
enum { COMPILE_LANE, VIDEO_LANE, LANES };
typedef struct {
    volatile unsigned state;
    LaneWork work;
    unsigned tasks, cores, handle;
} __attribute__((aligned(64))) Lane;
/* One producer, one worker. A compiler job usually completes without
 * a joiner. Only wake a waiter that has published its intention to
 * sleep. The CAS and completion exchange close the lost-wakeup race. */
enum { LANE_IDLE, LANE_RUN, LANE_STOP, LANE_JOIN };
static inline int lane_request_join(Lane *p){
    unsigned old=LANE_RUN;
    return __atomic_compare_exchange_n(&p->state,&old,LANE_JOIN,0,
        __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static inline int lane_complete(Lane *p){
    return __atomic_exchange_n(&p->state,LANE_IDLE,__ATOMIC_ACQ_REL)==LANE_JOIN;
}
typedef struct {
    int (*submit)(unsigned,LaneWork);
    void (*join)(unsigned);
    Lane lane[LANES];
} LanePool;
/* Probes and single-core frontends do not link the desktop scheduler. */
extern LanePool rpc_pool;
static inline int lane_enabled(unsigned i){
    return rpc_pool.lane[i].handle!=0;
}
static inline int lane_busy(unsigned i){
    return __atomic_load_n(&rpc_pool.lane[i].state,__ATOMIC_ACQUIRE)!=0;
}
#endif
