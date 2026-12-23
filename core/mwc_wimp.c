/* SPDX-License-Identifier: GPL-2.0-or-later
 * Experimental !CoreTest for a separately provisioned MWC test machine.
 * No worker is started without a click on Start MWC. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kernel.h>
#include <swis.h>
#include "worker.h"
#include "provider.h"
#include <unixlib/local.h>
int __riscosify_control=__RISCOSIFY_NO_PROCESS;
#define TASK 0x4b534154
static int task,win,running,stopping,exiting,ready;
static unsigned began,last,polls,joined,total,overlap;
static char header[112],status[112],stats[112];
static enum RunState state;
static unsigned now(void){return (unsigned)_swi(OS_ReadMonotonicTime,_RETURN(0));}
static void stop(void){
    stopping=1;
    if(running)cancel_batch();
}
static void shutdown_task(void) {
    if(task)_swix(Wimp_CloseDown,_INR(0,1),task,TASK);
    task=0;
}
static void check(_kernel_oserror *e) {
    if(!e)return;
    if(running){
        stop();
        exiting=1;
        return;
    }
    if(task)_swix(Wimp_ReportError,_INR(0,2),e,1,"MWC test");
    shutdown_task();exit(1);
}
static void icon(int x,int y,int w,char *label,int n,int button){
    int a[9]={win,x,y,x+w,y+48,button?0x1700313d:0x17000111,(int)label,-1,n};
    if(button==2)a[5]|=1<<22;
    check(_swix(Wimp_CreateIcon,_IN(1),a));
}
static void display(void){
    unsigned elapsed=now()-began;
    const char *s="Ready";
    switch(state) {
    case IDLE:s=ready?"Ready":"Unavailable";break;
    case BUSY:s=stopping?"Stopping":"Running";break;
    case VERIFYING:s="Verifying";break;
    case PASSED:s=joined==100?"Complete":"Stopped";break;
    case CANCELLED:s="Stopped";break;
    case FALLBACK:s="No worker";break;
    case FAILED:s="Failed";break;
    case RETAIN:s="Join failed. Keep task open";break;
    }
    snprintf(status,sizeof status,"%s    %u/100 joined    %u/64 blocks    %u.%02u s",
            s,joined,batch_progress(),elapsed/100,elapsed%100);
    snprintf(stats,sizeof stats,"%u KiB checked    %u polls    %u with progress",
            total*4,polls,overlap);
    if(win)for(int i=1;i<=2;i++){
        int change[4]={win,i,0,0};check(_swix(Wimp_SetIconState,_IN(1),change));
    }
    last=now();
}
static void launch(void) {
    state=launch_batch();
    running=state==BUSY;
    if(!running)ready=0;
}
static void service(void) {
    if(state==RETAIN)return;
    state=poll_batch();
    if(state==PASSED || state==CANCELLED) {
        joined++;
        total+=batch_progress();
        if(!stopping && !exiting && joined<100)launch();
        else running=0;
    } else if(state==FAILED || state==FALLBACK) {
        ready=running=0;
    }
    if(state==RETAIN || !running || now()-last>=20)display();
}
int main(int argc,char **argv){
    _kernel_swi_regs r;
    int messages[]={0},a[64],event;
    ready=discover_mwc(&r);
    if(ready)snprintf(header,sizeof header,"MWC %d.%02d    level %d    %d workers advertised",
        r.r[0]/100,r.r[0]%100,r.r[8],r.r[1]);
    else strcpy(header,"No compatible MWC provider. Worker disabled.");
    int test=argc==2 && !strcmp(argv[1],"-check");
    check(_swix(Wimp_Initialise,_INR(0,3)|_OUT(1),380,TASK,"MWC test",messages,&task));
    began=now();display();
    int window[22]={64,200,1164,540,0,0,-1,0x87000012,0x01070207,0x000c0301,
                    0,-340,1100,0,0x3d,0,1,0};
    strcpy((char*)&window[18],"MWC test");
    check(_swix(Wimp_CreateWindow,_IN(1)|_OUT(0),window,&win));
    icon(36,-68,1028,header,sizeof header,0);
    icon(36,-134,1028,status,sizeof status,0);
    icon(36,-200,1028,stats,sizeof stats,0);
    icon(36,-290,264,"Start MWC",10,ready?1:2);
    icon(410,-290,252,"Stop",5,1);
    icon(800,-290,252,"Quit",5,1);
    a[0]=win;memcpy(a+1,window,28);check(_swix(Wimp_OpenWindow,_IN(1),a));
    if(test){
        /* Stay on Core 0. Avoid pathname conversion on the ELF runtime's
           growing stack. FileSwitch OS_File 10 saves an exact typed block. */
        static char report[256];
        int n=snprintf(report,sizeof report,"%s\nWimp initialised. No launch requested.\n",header);
        int ok=n>0 && n<(int)sizeof report &&
            !_swix(OS_File,_INR(0,2)|_INR(4,5),10,"<MWCLab$Dir>.Discovery",0xfff,report,report+n);
        shutdown_task();return ok?0:1;
    }
    while(!exiting || running) {
        uint32_t before=batch_progress();
        event=-1;
        if(running && state!=RETAIN)check(_swix(Wimp_Poll,_INR(0,1)|_OUT(0),0,a,&event));
        else check(_swix(Wimp_PollIdle,_INR(0,2)|_OUT(0),0,a,now()+50,&event));
        if(running && state!=RETAIN) {
            polls++;
            if(batch_progress()>before)overlap++;
        }
        if(event==2)check(_swix(Wimp_OpenWindow,_IN(1),a));
        if(event==3 || ((event==17 || event==18) && !a[4])){exiting=1;stop();}
        if(event==6 && a[3]==win && (a[2]&5)) {
            if(a[4]==3 && !running && ready && !exiting) {
                stopping=joined=total=polls=overlap=0;
                began=now();launch();display();
            }
            if(a[4]==4)stop();
            if(a[4]==5){exiting=1;stop();}
        }
        if(running)service();
    }
    shutdown_task();return state==FAILED;
}