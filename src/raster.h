/* SPDX-License-Identifier: GPL-2.0-or-later
 * Queue disjoint, bounds-checked spans from the beginning of a frame.
 * During conversion the guest owns all DMA sources and the palette.
 * Flush before cursor compositing or handing the bitmap to the Wimp. */
#include "lanes.h"
typedef struct { uint32_t *dst; const uint8_t *src; unsigned n; } ScanSpan;
static ScanSpan spans[1024];
static unsigned span_count,span_pixels,span_limit,span_pending,split_at;
unsigned split_frames;
/* Spans begin on a 16-byte DMA boundary, so whole words can be read. With
 * -mno-unaligned-access a memcpy here would become four byte loads. */
static inline void convert_span(uint32_t *dst,const uint8_t *src,unsigned n){
    if(thr.bpp==3){
        const uint32_t *in=(const uint32_t *)src,*pal=thr.palette;
        for(uint32_t *end=dst+n;dst<end;dst+=4){
            uint32_t v=*in++;
            dst[0]=pal[v&255];dst[1]=pal[v>>8&255];
            dst[2]=pal[v>>16&255];dst[3]=pal[v>>24];
        }
    }else if(thr.bpp==2){
        /* The caller rounds these to whole DMA words, 32 pixels. */
        const uint32_t *in=(const uint32_t *)src,*pal=thr.palette;
        for(uint32_t *end=dst+n;dst<end;dst+=8){
            uint32_t v=*in++;
            dst[0]=pal[v&15];dst[1]=pal[v>>4&15];
            dst[2]=pal[v>>8&15];dst[3]=pal[v>>12&15];
            dst[4]=pal[v>>16&15];dst[5]=pal[v>>20&15];
            dst[6]=pal[v>>24&15];dst[7]=pal[v>>28];
        }
    }else if(thr.bpp==4){
        /* VIDC20 format: xBBB BBGG GGGR RRRR. Eight pixels at a time. */
#ifdef RPCEMU_NEON_SWITCH
        if(neon_on && deep_ready){vidc_neon_deep(dst,src,n,deep_table[0]);return;}
#endif
        const uint32_t *in=(const uint32_t *)src;
        for(uint32_t *end=dst+n;dst<end;dst+=2){
            uint32_t v=*in++;
            dst[0]=thr.pal[v&255].r|thr.pal[v>>4&255].g|thr.pal[v>>8&255].b;
            dst[1]=thr.pal[v>>16&255].r|thr.pal[v>>20&255].g|thr.pal[v>>24].b;
        }
    }else{
#ifdef RPCEMU_NEON_SWITCH
        if(neon_on && n>=4 && !(n&3)){vidc_neon_copy(dst,src,n);return;}
#endif
        const uint32_t *in=(const uint32_t *)src;
        for(unsigned x=0;x<n;x++)dst[x]=in[x]&0xffffffu;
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
    if(neon_on && n>=4 && !(n&3) && (thr.bpp==6 || (thr.bpp==4 && deep_ready))){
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
