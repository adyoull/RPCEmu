/* SPDX-License-Identifier: GPL-2.0-or-later
 * A portable packet integrity self-test and native diagnostic Wimp task.
 * The local loop deliberately does not claim a secondary-core result. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <kernel.h>
#include <swis.h>
#include "queue.h"
#include "provider.h"

#define TASK 0x4b534154
static int task, win, running, failed;
static Queue requests, replies;
static char status[96], provider[96];
static unsigned cycles, jobs, began, last;
static unsigned now(void){return _swi(OS_ReadMonotonicTime,_RETURN(0));}
static void finish(void){ if(task)_swix(Wimp_CloseDown,_INR(0,1),task,TASK); }
static void check(_kernel_oserror *e){
    if(!e)return;
    if(task)_swix(Wimp_ReportError,_INR(0,2),e,1,"CoreTest");
    else fprintf(stderr,"%s\n",e->errmess);
    exit(1);
}
static void discover(void){
    int swi;
    _kernel_swi_regs regs={{0}};
    if(!_swix(OS_SWINumberFromString,_IN(1)|_OUT(0),"CoreManager_Enumerate",&swi) &&
       !_kernel_swi(swi,&regs,&regs)) {
        snprintf(provider,sizeof provider,"CoreManager reports %d MWC workers. Local test only.",regs.r[1]);
    } else if(discover_mwc(&regs)){
        snprintf(provider,sizeof provider,"MWC level %d reports %d workers. Local test only.",regs.r[8],regs.r[1]);
    } else strcpy(provider,"No MWC. Running on primary core only.");
}
static int cycle(void){
    Packet p;
    for(unsigned i=0;i<DEPTH;i++)
        if(!push(&requests,request(i,i==DEPTH-1?STOP:WORK)))return 0;
    if(push(&requests,request(123,WORK)))return 0;
    while(pop(&requests,&p))if(!push(&replies,compute(p)))return 0;
    for(unsigned i=0;i<DEPTH;i++)
        if(!pop(&replies,&p)||!verify(p,i,i==DEPTH-1))return 0;
    cycles++; jobs+=DEPTH;
    return !pop(&requests,&p)&&!pop(&replies,&p);
}
static void refresh(void) {
    unsigned elapsed=now()-began;
    snprintf(status,sizeof status,"%s   %u cycles   %u replies   %u.%02u s",
             failed?"FAILED":running?"Running":"Stopped",cycles,jobs,elapsed/100,elapsed%100);
    if(win){int change[4]={win,1,0,0};check(_swix(Wimp_SetIconState,_IN(1),change));}
}
static void icon(int x,int y,int w,char *label,int n,int button){
    int a[9]={win,x,y,x+w,y+48,button?0x1700313d:0x17000111,(int)label,-1,n};
    check(_swix(Wimp_CreateIcon,_IN(1),a));
}
int main(int argc,char **argv){
    int messages[]={0},a[64],event,done=0;
    if(argc>1 && !strcmp(argv[1],"-test")){
        discover();puts(provider);began=now();
        for(int i=0;i<100;i++)if(!cycle())return 1;
        refresh();puts(status);return 0;
    }
    check(_swix(Wimp_Initialise,_INR(0,3)|_OUT(1),380,TASK,"CoreTest",messages,&task));
    atexit(finish);
    discover();began=now();refresh();
    int window[22]={64,200,1064,460,0,0,-1,0x87000012,0x01070207,0x000c0301,
                    0,-260,1000,0,0x3d,0,1,0};
    strcpy((char*)&window[18],"CoreTest");
    check(_swix(Wimp_CreateWindow,_IN(1)|_OUT(0),window,&win));
    icon(36,-68,930,provider,sizeof provider,0);
    icon(36,-134,930,status,sizeof status,0);
    icon(36,-224,264,"Start local",12,1);
    icon(360,-224,252,"Stop",5,1);
    icon(700,-224,252,"Quit",5,1);
    a[0]=win;memcpy(a+1,window,28);check(_swix(Wimp_OpenWindow,_IN(1),a));
    while(!done){
        if(running)check(_swix(Wimp_Poll,_INR(0,1)|_OUT(0),0,a,&event));
        else check(_swix(Wimp_PollIdle,_INR(0,2)|_OUT(0),0,a,now()+50,&event));
        if(event==2)check(_swix(Wimp_OpenWindow,_IN(1),a));
        if(event==3 || ((event==17 || event==18) && !a[4]))done=1;
        if(event==6 && a[3]==win && (a[2]&5)){
            if(a[4]==2 && !failed && !running){began=now();running=1;cycles=jobs=0;}
            if(a[4]==3 && running){running=0;refresh();}
            if(a[4]==4)done=1;
        }
        if(running && !done) {
            if(!cycle()){running=0;failed=1;}
            if(failed || now()-last>=20){refresh();last=now();}
        }
    }
    return failed;
}
