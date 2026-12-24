/* SPDX-License-Identifier: GPL-2.0-or-later
 * Compile a snapshot in private storage. Only the guest can publish code,
 * after validating the cache generation and synchronising on its own core.
 * Branches inside the staged image are PC-relative. */
#include "lanes.h"
static struct {
    Loop block;
    unsigned index,version,pending;
} staging;
unsigned background_installs,straight_slots,straight_links,mul_blocks;
static void emit_block(const Loop *b,NativeLoop *e){
    e->base=15;
    e->stores=e->muls=0;
    e->fn=compile_resident(b,e);
    e->linked=e->fn?(b->branch?1:2):0;
    if(!e->fn)e->fn=compile_loop(b,e);
}
static void compile_snapshot(void){
    emit_block(&staging.block,&staged_image);
}
static void collect_block(void){
    if(!staging.pending || lane_busy(COMPILE_LANE))return;
    staging.pending=0;
    NativeLoop *e=emitted+staging.index,*p=&staged_image;
    if(e->version!=staging.version || !p->fn)return;
    memcpy(e->code,p->code,p->size*4);
    if(_swix(OS_SynchroniseCodeAreas,_INR(0,2),1,e->code,e->code+p->size-1))return;
    e->linked=p->linked;e->base=p->base;e->stores=p->stores;e->muls=p->muls;
    e->fn=(LoopFn)e->code;
    background_installs++;
    native_compiles++;
    if(e->muls)mul_blocks++;
}
static void queue_block(Loop *b,NativeLoop *e){
    if(lane_enabled(COMPILE_LANE)){
        /* A busy helper owns the snapshot. Run decoded this time and
         * retry on the next visit instead of stalling the guest to emit. */
        if(staging.pending){b->seen=31;return;}
        /* Emitters only inspect decoded operations and metadata. Leave
         * the validation words in the guest-owned cache. */
        Loop *snapshot=&staging.block;
        snapshot->count=b->count;
        snapshot->branch=b->branch;
        snapshot->delta=b->delta;
        snapshot->stable=b->stable;
        snapshot->has_store=b->has_store;
        snapshot->psr_index=b->psr_index;
        memcpy(snapshot->ops,b->ops,b->count*sizeof b->ops[0]);
        staging.index=b-loops;
        staging.version=e->version;
        staging.pending=rpc_pool.submit(COMPILE_LANE,compile_snapshot);
        if(staging.pending)return;
    }
    emit_block(b,e);
    if(e->fn){native_compiles++;if(e->muls)mul_blocks++;}
}
/* A strip may use a single invariant aligned word. Never bypass a
 * device, write-protected mapping, dirty-page trap or code alias. Even
 * for data on this page the next block must validate its source anew. */
static unsigned straight_run(const Loop *b,const NativeLoop *e){
    uintptr_t ptr=0;
    if(e->base<15){
        uint32_t a=arm.reg[e->base];
        uintptr_t read=vraddrl[a>>12],write=vwaddrl[a>>12];
        if((a&3) || (read&1))return run_decoded(b);
        ptr=read+a;
        if(e->stores && ((write&3) || write!=read ||
           ptr-(uintptr_t)b->source < b->checked*4))return run_decoded(b);
    }
    unsigned n=e->fn(arm.reg,NULL,NULL,ptr);
    native_slots+=n;straight_slots+=n;
    native_stores+=e->stores;
    native_loads+=b->always_loads;
    if(b->psr_index==15)native26_slots+=n;
    return n;
}
