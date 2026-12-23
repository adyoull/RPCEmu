/* SPDX-License-Identifier: GPL-2.0-or-later
 * Queue disjoint, bounds-checked spans from the beginning of a frame.
 * During conversion the guest owns all DMA sources and the palette.
 * Flush before cursor compositing or handing the bitmap to the Wimp. */
#include "lanes.h"
typedef struct { uint32_t *dst; const uint8_t *src; unsigned n; } ScanSpan;
static ScanSpan spans[1024];
static unsigned span_count,span_pixels,span_limit,span_pending,split_at;
unsigned split_frames;
static inline void convert_span(uint32_t *dst,const uint8_t *src,unsigned n){
    if(thr.bpp==3){
        for(unsigned x=0;x<n;x++)dst[x]=thr.palette[src[x]];
    }else{
#ifdef RPCEMU_NEON_SWITCH
        if(neon_on && n>=4 && !(n&3)){vidc_neon_copy(dst,src,n);return;}
#endif
        for(unsigned x=0;x<n;x++){
            uint32_t v;
            memcpy(&v,src+4*x,4);
            dst[x]=v&0xffffffu;
        }
    }
}
static void convert_batch(void){
    for(unsigned i=split_at;i<span_count;i++)
        convert_span(spans[i].dst,spans[i].src,spans[i].n);
}
static void convert_prefix(void){
    for(unsigned i=0;i<split_at;i++)
        convert_span(spans[i].dst,spans[i].src,spans[i].n);
}
static void span_begin(void){
    split_at=span_count=span_pixels=span_pending=0;
    span_limit=lane_enabled(VIDEO_LANE)?(unsigned)thr.vidc_xsize*thr.vidc_ysize/2:0;
    if(span_limit>262144)span_limit=262144;
}
static inline void span_copy(uint32_t *dst,const uint8_t *src,unsigned n){
#ifdef RPCEMU_NEON_SWITCH
    if(thr.bpp!=3 && neon_on && n>=4 && !(n&3)){
        vidc_neon_runs++;vidc_neon_pixels+=n;
    }
#endif
    if(!span_limit){convert_span(dst,src,n);return;}
    spans[span_count++]=(ScanSpan){dst,src,n};
    span_pixels+=n;
    if(span_pixels>=span_limit || span_count==1024){
        span_limit=0;
        /* The ARM worker cannot request another compilation during
         * scanout. Lend the idle JIT worker a separate group of spans. */
        if(span_pixels>=65536 && span_count>1 && lane_enabled(COMPILE_LANE) &&
           !lane_busy(COMPILE_LANE)){
            split_at=span_count/2;
            if(rpc_pool.submit(COMPILE_LANE,convert_prefix)){
                span_pending=2;
                split_frames++;
            }else split_at=0;
        }
        if(rpc_pool.submit(VIDEO_LANE,convert_batch))span_pending|=1;
        else convert_batch();
    }
}
static void span_end(void){
    if(span_pending&1)rpc_pool.join(VIDEO_LANE);
    if(span_pending&2)rpc_pool.join(COMPILE_LANE);
    if(span_limit && span_count)convert_batch();
}
