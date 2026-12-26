/* SPDX-License-Identifier: GPL-2.0-or-later
 * Read-only presentation. Keep both pages from one sample so inspecting
 * registers while frozen never consults the running guest. */
#ifndef RPC_INSPECTOR_H
#define RPC_INSPECTOR_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { INS_ROWS=11, INS_CHARS=64, INS_INTERVAL=50 };
typedef struct {
    uint64_t slots;
    uint32_t time,native,frames,read,written,calls,epoch;
} InspectorCounts;
typedef struct {
    InspectorCounts count;
    const char *name,*processor,*speed;
    unsigned reg[16],pc,status,mode;
    unsigned cpu_core,mwc_build,compiled,fs_op,reason,last_error,fs_errors;
    unsigned sectors_in,sectors_out,tx,rx,drops,net_errors,plot_errors;
    unsigned width,height;
    int legacy,paused,translated,requested,worker,neon,network,network_ready;
    int host,shared,disc; /* 0 unavailable, 1 read only, 2 writable */
} InspectorSample;
typedef struct {
    InspectorCounts previous;
    int valid,paused;
    char page[2][INS_ROWS][INS_CHARS];
} InspectorData;

static const char *const inspector_labels[2][INS_ROWS]={
    {"Machine","Processor","Execution","Guest core","Display","Drives",
     "File traffic","Last file call","HDD sectors","Network","Errors"},
    {"Machine","Next PC","Flags","R0 / R1","R2 / R3","R4 / R5","R6 / R7",
     "R8 / R9","R10 / R11","R12 / SP","LR / R15"}
};
static const char *inspect_mode(unsigned mode){
    switch(mode&15){
    case 0:return "User";case 1:return "FIQ";case 2:return "IRQ";case 3:return "Supervisor";
    case 7:return "Abort";case 11:return "Undefined";case 15:return "System";
    default:return "Unknown";
    }
}
static const char *inspect_access(int n){
    return n==2?"RW":n==1?"RO":"off";
}
static const char *inspect_call(unsigned op,unsigned reason){
    switch(op){
    case 0:return "Open";case 1:return "Read";case 2:return "Write";
    case 3:return "File arguments";case 4:return "Close";
    case 5:
        switch(reason){
        case 0:return "Save";case 5:return "Catalogue";case 6:return "Delete";
        case 7:return "Create file";case 8:return "Create directory";case 255:return "Load";
        default:return "File metadata";
        }
    case 9:return "Name disc";
    case 6:
        switch(reason){
        case 8:return "Rename";case 14:case 15:case 19:return "Read directory";
        case 16:return "Shutdown";default:return "Filing system";
        }
    default:return "Other";
    }
}
/* Unsigned differences allow single wraps. Discard the rate baseline
 * across pauses, resets and long scheduling gaps. */
static void inspect_format(InspectorData *d,const InspectorSample *s){
    InspectorCounts c=s->count,p=d->previous;
    uint32_t dt=c.time-p.time;
    uint64_t slots=c.slots-p.slots;
    int rates=d->valid && !d->paused && !s->paused && dt && dt<=500 &&
              c.epoch==p.epoch && c.slots>=p.slots && slots<=UINT32_MAX;
    char (*a)[INS_CHARS]=d->page[0],(*r)[INS_CHARS]=d->page[1];
    const char *state=s->paused?"Paused":"Running";
    snprintf(a[0],INS_CHARS,"%.10s   %s   %s",s->name,s->processor,state);
    snprintf(a[1],INS_CHARS,"%s   %u-bit   PC &%08X",s->speed,s->legacy?26:32,s->pc);
    if(rates){
        unsigned tenths=(unsigned)(slots/(1000u*dt));
        char code[28]="Interpreter";
        if(s->translated){
            uint32_t n=c.native-p.native;
            if(slots && n<=slots)
                snprintf(code,sizeof code,"%u%% generated ARM",(unsigned)(100ull*n/slots));
            else strcpy(code,"Native");
        }
        snprintf(a[2],INS_CHARS,"%u.%u M/s   %s",tenths/10,tenths%10,code);
    }else strcpy(a[2],s->paused?"Paused":"Sampling...");
    char core[26]="Core 0";
    if(s->worker){
        if(s->cpu_core)snprintf(core,sizeof core,"MWC core %u",s->cpu_core);
        else strcpy(core,"MWC starting");
    }else if(s->requested)strcpy(core,"Core 0 (fallback)");
    if(s->worker && s->mwc_build)
        snprintf(a[3],INS_CHARS,"%s   v%u.%02u   %u blocks",core,
                 s->mwc_build/100,s->mwc_build%100,s->compiled);
    else snprintf(a[3],INS_CHARS,"%s   %u blocks",core,s->compiled);
    char fps[24]="";
    if(rates)snprintf(fps,sizeof fps,"   %u fps",(unsigned)((uint64_t)(c.frames-p.frames)*100/dt));
    snprintf(a[4],INS_CHARS,"%u x %u%s   NEON %s",s->width,s->height,fps,s->neon?"on":"off");
    snprintf(a[5],INS_CHARS,"HostFS %s   Shared %s",inspect_access(s->host),inspect_access(s->shared));
    if(!s->host && !s->shared)strcpy(a[6],"Off");
    else if(!rates)strcpy(a[6],s->paused?"Paused":"Sampling...");
    else {
        unsigned in=(unsigned)((uint64_t)(c.read-p.read)*100/(1024*dt));
        unsigned out=(unsigned)((uint64_t)(c.written-p.written)*100/(1024*dt));
        snprintf(a[6],INS_CHARS,"Read %u   Write %u KB/s",in,out);
    }
    if(c.calls)snprintf(a[7],INS_CHARS,"%s   %u calls",inspect_call(s->fs_op,s->reason),c.calls);
    else strcpy(a[7],"None");
    if(s->disc)snprintf(a[8],INS_CHARS,"%s   Read %u   Written %u",
        inspect_access(s->disc),s->sectors_in,s->sectors_out);
    else strcpy(a[8],"No image");
    if(!s->network)strcpy(a[9],"Off");
    else if(!s->network_ready)strcpy(a[9],"NAT waiting for guest driver");
    else snprintf(a[9],INS_CHARS,"NAT   TX %u   RX %u   Drop %u",s->tx,s->rx,s->drops);
    char error[16]="";
    if(s->fs_errors)snprintf(error,sizeof error," (&%02X)",s->last_error);
    snprintf(a[10],INS_CHARS,"FS %u%s   Net %u   Plot %u",s->fs_errors,error,s->net_errors,s->plot_errors);
    memcpy(r[0],a[0],INS_CHARS);
    snprintf(r[1],INS_CHARS,"&%08X   %u-bit %s",s->pc,s->legacy?26:32,inspect_mode(s->mode));
    snprintf(r[2],INS_CHARS,"N %u     Z %u     C %u     V %u",
        s->status>>31,(s->status>>30)&1,(s->status>>29)&1,(s->status>>28)&1);
    for(unsigned i=0;i<8;i++)
        snprintf(r[3+i],INS_CHARS,"&%08X          &%08X",s->reg[i*2],s->reg[i*2+1]);
    d->previous=c;d->valid=1;d->paused=s->paused;
}
#endif
