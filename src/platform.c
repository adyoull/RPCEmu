/* SPDX-License-Identifier: GPL-2.0-or-later
 * RPCEmu host platform. HostFS runs on the Wimp thread. */
#include "platform.h"
#include "hostfs.h"
#include "iomd.h"
#include "arm.h"
#include "mem.h"
#include "vidc20.h"
#include "sound.h"
#include "romload.h"
#include "net.h"
#include "podulerom.h"
#include "ide.h"
#include "cdrom-iso.h"
#include "squash.h"
#include "vram402.h"
#include <string.h>
#include <stdarg.h>
#include <stddef.h>

#include "handoff.h"
#include "lanes.h"
#include "clock_follow.h"
LanePool rpc_pool;
static GuestClock wall;
static unsigned partial;
#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
static unsigned wall_time(void){return (unsigned)_swi(OS_ReadMonotonicTime,_RETURN(0));}
#else
static unsigned wall_time(void){return 0;}
#endif
#if defined(__riscos__) && defined(RPCEMU_NEON_SWITCH)
void (*rpc_dispatch)(HostAction,void *);
typedef struct { int x,y;uint32_t *pixels; } Resize;
static void resize_on_host(void *p){
    Resize *a=p;a->pixels=frame_resize(a->x,a->y);
}
typedef struct { const char *fmt; va_list ap;int fatal; } MessageArgs;
static void message_on_host(void *p){
    MessageArgs *m=p;char s[512];
    vsnprintf(s,sizeof s,m->fmt,m->ap);
    trace_line(s);
    if(m->fatal){report_error(s);exit(1);}
}
#define SEND_MESSAGE(is_fatal) do { \
    MessageArgs m;m.fmt=fmt;m.fatal=is_fatal;va_start(m.ap,fmt); \
    rpc_dispatch(message_on_host,&m);va_end(m.ap); \
    if(is_fatal)__builtin_unreachable(); \
}while(0)
#endif
Frame *frame;
#ifndef RPCEMU_MWC_TRIAL
static void *frame_block;
#endif
int width,height,out_w,out_h,dirty_low,dirty_high;
unsigned updates,frames,allocations;
uint64_t guest_ns,executed;
static uint64_t next_irq,next_frame,io_ns;
const char *image_path;
static const char *rom_path;
static int synthetic;

void rpclog(const char *fmt,...) {
#ifdef SEND_MESSAGE
    if(rpc_dispatch){SEND_MESSAGE(0);return;}
#endif
    char s[512]; va_list ap;
    va_start(ap,fmt); vsnprintf(s,sizeof s,fmt,ap); va_end(ap);
    trace_line(s);
}
void error(const char *fmt,...) {
#ifdef SEND_MESSAGE
    if(rpc_dispatch){SEND_MESSAGE(0);return;}
#endif
    char s[252]; va_list ap;
    va_start(ap,fmt); vsnprintf(s,sizeof s,fmt,ap); va_end(ap);
    trace_line(s);
}
void fatal(const char *fmt,...) {
#ifdef SEND_MESSAGE
    if(rpc_dispatch){SEND_MESSAGE(1);}
#endif
    char s[252]; va_list ap;
    va_start(ap,fmt); vsnprintf(s,sizeof s,fmt,ap); va_end(ap);
    trace_line(s); report_error(s); exit(1);
}
const char *rpcemu_get_datadir(void) { return ""; }
void loadroms(void) {
    if(synthetic){memset(romb,0,ROMSIZE);return;}
    FILE *f=fopen(rom_path,"rb");
    long n;
    if(!f) fatal("Cannot open ROM. Choose a raw Risc PC ROM.");
    uint8_t header[20];
    if(fread(header,1,sizeof header,f)!=sizeof header)fatal("ROM must be 2, 4, 6 or 8 MB.");
    if(!memcmp(header,"SQSH",4)){
        uint32_t size=header[4]|((uint32_t)header[5]<<8)|
                      ((uint32_t)header[6]<<16)|((uint32_t)header[7]<<24);
        if(!size || size>ROMSIZE || size%2097152)
            fatal("Squashed ROM must expand to 2, 4, 6 or 8 MB.");
        int ok=squash_rom(f,romb,size);
        fclose(f);
        if(!ok)fatal("Invalid or unsupported Squash ROM (expected 12-bit block format).");
        rpclog("Squash ROM %lu bytes\n",(unsigned long)size);
        n=size;
    }else{
        if(fseek(f,0,SEEK_END) || (n=ftell(f))<2097152 || n>ROMSIZE || n%2097152)
            fatal("ROM must be 2, 4, 6 or 8 MB.");
        rewind(f);
        if(fread(romb,1,n,f)!=(size_t)n) fatal("Short ROM read");
        fclose(f);
        rpclog("Raw ROM %ld bytes\n",n);
    }
    if(vram402_apply(rom,(size_t)n,config.vram_size))
        rpclog("RISC OS 4.02: enabled 8 MB VRAM in guest memory\n");
}
void start_machine(const char *path,const char *disc,unsigned mb, Model model,unsigned rate,unsigned video_mb) {
    if(mb<16 || mb>256 || (mb & (mb-1)) || (unsigned)model>Model_RPCSA110 ||
       (video_mb!=2 && video_mb!=8) || !path || rate<10 || rate>60) fatal("Unsupported machine configuration");
    config.mem_size=mb; config.vram_size=video_mb; config.refresh=rate;
    config.soundenabled=config.mousehackon=config.cpu_idle=0;
    rom_path=path; image_path=disc;
    resetfpa();
    rpcemu_model_changed(model);
    next_irq=2000000; next_frame=1000000000u/rate;
    rpcemu_start();
}
/* Only called on core 0 after all workers have stopped. Leave the
 * application, its Wimp windows and the user's profile files intact. */
void stop_machine(void){
    hostfs_reset();
    hostfs_enabled=0;
    iso_close();
    ide_close_image();
    net_close();
    closepodulerom();
    image_path=rom_path=NULL;
    mem_close();
#ifndef RPCEMU_MWC_TRIAL
    free(frame_block);frame_block=NULL;
#endif
    frame=NULL;
    width=height=out_w=out_h=dirty_low=dirty_high=0;
    /* allocations stays monotonic so the first sprite forces a full plot. */
    updates=frames=image_reads=0;
    guest_ns=executed=io_ns=0;
    partial=inscount=hostfs_elapsed_cs=0;
    memset(&wall,0,sizeof wall);
    memset(&iomd,0,sizeof iomd);
    iomd_timer_resync(0);
}
/* No guest firmware or media in the CPU and scanout workload. */
void start_trial_machine(void){
    synthetic=1;
    start_machine("",NULL,32,Model_RPCSA110,30,2);
    synthetic=0;
}
/* Capped modes retain the 20 Mslot/s scheduler. A pause discards
 * elapsed host time without moving the guest clock backwards. */
void guest_clock_resume(unsigned time,int realtime){
    /* Keep the fractional timer position across live speed changes.
     * Count the old partial interval at its original rate, once. */
    if(wall.enabled!=(unsigned)realtime){
        guest_ns+=partial*(wall.enabled?1u:50u);
        partial=0;
    }
    clock_anchor(&wall,time-hostfs_elapsed_cs,guest_ns,realtime);
}
/* IOMD latch reads must see time pass inside a 10,000-slot device
 * interval. RISC OS 4.02 polls the low byte for short I2C delays.
 * inscount includes completed 200-slot blocks of the current quantum.
 * Take the difference modulo 2^32 so a counter wrap is harmless. */
uint64_t rpcemu_nsec_timer_ticks(void) {
    uint32_t in_quantum=inscount-(uint32_t)executed;
    return guest_ns+(partial+in_quantum)*(wall.enabled?1u:50u)+io_ns;
}
/* FileSwitch blocks guest execution. Exclude this time from the
 * wall follower and repay it exactly once to IOMD. Drain at instruction
 * boundaries so several large transfers cannot starve the next tick. */
unsigned guest_centiseconds(void){return (unsigned)((guest_ns+io_ns)/10000000u);}
static void service_file_clock(void){
    if(hostfs_pending_cs && !(iomd.irqa.status & IOMD_IRQA_TIMER_0)){
        hostfs_pending_cs--;
        io_ns+=10000000u;
        iomd_update_timers(rpcemu_nsec_timer_ticks());
    }
}
void file_clock_boundary(void){
    if(wall.enabled)service_file_clock();
}
void run_quantum(void) {
    uint32_t before=inscount;
    execrpcemu();
    unsigned n=inscount-before;
    executed+=n;
    partial+=n;
    if(!wall.enabled)service_file_clock();
    /* Periodic IRQ and video deadlines remain independent of Wimp polls. */
    if(partial<10000)return;
    if(wall.enabled)guest_ns=clock_advance(&wall,wall_time()-hostfs_elapsed_cs,guest_ns,partial);
    else guest_ns+=partial*50u;
    partial=0;
    if(guest_ns>=next_irq) {gentimerirq(guest_ns+io_ns); next_irq+=2000000;}
    if(config.network_type==NetworkType_NAT && !(executed%100000u))net_poll();
    if(guest_ns>=next_frame) {
        frames++;
        drawscr(); iomd_flyback(1);
        next_frame+=1000000000u/config.refresh;
    }
}
void run_slice(void) {
    for(unsigned i=0;i<5;i++)run_quantum();
}
void describe(char *s,size_t size) {
    snprintf(s,size,"slots=%luK pc=%08lx frames=%u updates=%u %dx%d reads=%u",
        (unsigned long)(executed/1000),(unsigned long)PC,frames,updates,width,height,image_reads);
}
uint32_t *frame_resize(int x,int y) {
#if defined(__riscos__) && defined(RPCEMU_NEON_SWITCH)
    if(rpc_dispatch){
        Resize a={x,y,NULL};rpc_dispatch(resize_on_host,&a);return a.pixels;
    }
#endif
    if(x<=0 || y<=0 || x>2048 || y>1536) fatal("VIDC display outside limits");
    if(frame && x==width && y==height) return frame->pixels;
    unsigned bytes=offsetof(Frame,pixels)+x*y*4u;
#ifdef RPCEMU_MWC_TRIAL
    /* A worker must not allocate a sprite in core 0's UnixLib heap. */
    static uint32_t store[sizeof(Frame)/4+2048*1536] __attribute__((aligned(64)));
    Frame *p=(Frame *)store;
    memset(p,0,bytes);
#else
    /* Start the pixels on a cache line. Their place in the sprite would
     * otherwise make most vector stores straddle two lines. */
    void *raw=calloc(1,bytes+64);
    if(!raw) fatal("Out of memory for sprite");
    uintptr_t at=((uintptr_t)raw+offsetof(Frame,pixels)+63)&~(uintptr_t)63;
    Frame *p=(Frame *)(at-offsetof(Frame,pixels));
    free(frame_block);
    frame_block=raw;
#endif
    frame=p; allocations++;
    width=x; height=y;
    p->size=p->end=bytes; p->count=1; p->first=16; p->next=bytes-16;
    strcpy(p->name,"screen"); p->width=x-1; p->height=y-1; p->right=31;
    p->image=p->mask=44; p->mode=(6u<<27)|(90u<<14)|(90u<<1)|1;
    dirty_low=0; dirty_high=y;
    return p->pixels;
}
void rpcemu_video_update(const uint32_t *pixels,int w,int h,int lo,int hi,int dbl,int hw,int hh) {
    (void)dbl;
    if(!frame || pixels!=frame->pixels || w!=width || h!=height) fatal("Invalid VIDC surface");
    if(out_w!=hw || out_h!=hh) {dirty_low=0;dirty_high=h;}
    out_w=hw;out_h=hh;
    if(lo<0 || lo>=h || hi<=lo) {lo=0; hi=h;}
    if(lo<dirty_low) dirty_low=lo;
    if(hi>dirty_high) dirty_high=hi>h?h:hi;
    updates++;
}
uint32_t frame_hash(void) {
    uint32_t h=2166136261u;
    if(!frame) return 0;
    for(int i=0;i<width*height;i++) h=(h^frame->pixels[i])*16777619u;
    return h;
}
void vidcstartthread(void){}
void vidcendthread(void){}
void vidcwakeupthread(void){vidcthread();}
int vidctrymutex(void){return 1;}
void vidcreleasemutex(void){}
void rpcemu_move_host_mouse(uint16_t x,uint16_t y){(void)x;(void)y;}
void sound_thread_start(void){}
void sound_thread_close(void){}
void sound_thread_wakeup(void){}
void plt_sound_init(uint32_t n){(void)n;}
void plt_sound_restart(void){}
void plt_sound_pause(void){}
int32_t plt_sound_buffer_free(void){return 0;}
void plt_sound_buffer_play(uint32_t r,const char *s,uint32_t n){(void)r;(void)s;(void)n;}
