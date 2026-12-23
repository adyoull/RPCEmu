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
} Lane;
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
