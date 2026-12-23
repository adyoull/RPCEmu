/* SPDX-License-Identifier: GPL-2.0-or-later
 * Run each case in a fresh process, just like a new RPCEmu task. */
#include <assert.h>
#include <string.h>
#include "../core/provider.h"
typedef struct { int r[10]; } _kernel_swi_regs;
static const char *scenario;
static int probes,creates,exits;
static void record(const char *s,...){(void)s;}
unsigned entry(unsigned arg){return arg;}
static int discover_mwc(_kernel_swi_regs *r){
    probes++;
    *r=(_kernel_swi_regs){{118,3,54000000,0,0,0,0,100,16,0}};
    if(!strcmp(scenario,"absent"))return 0;
    if(!strcmp(scenario,"old"))r->r[0]=117;
    if(!strcmp(scenario,"level"))r->r[8]=15;
    if(!strcmp(scenario,"none"))r->r[1]=0;
    return compatible_mwc(100,r->r);
}
static int _kernel_swi(int n,_kernel_swi_regs *in,_kernel_swi_regs *r){
    (void)in;
    switch(n){
    case 101:creates++;r->r[0]=42;return !strcmp(scenario,"refused");
    case 106:r->r[0]=5;return 0; /* fault after launch */
    case 111:exits++;return 0;
    default:assert(0);return 1;
    }
}
#include "../src/mwc_job.h"
int main(int argc,char **argv){
    assert(argc==2);scenario=argv[1];
    assert(select_job(0,10)==JOB_LOCAL && !probes && !creates);
    if(!strcmp(scenario,"fault")){
        assert(select_job(1,10)==JOB_WORKER && active_thread==42);
        assert(poll_job(10)<0);
        assert(select_job(0,10)==JOB_ERROR && select_job(1,10)==JOB_ERROR);
    }else{
        times[4]=2;
        assert(select_job(1,10)==JOB_LOCAL && !active_thread && times[4]==0);
        assert(select_job(1,10)==JOB_LOCAL && probes==1);
        assert(creates==!strcmp(scenario,"refused"));
    }
    stop_workers();stop_workers();
    assert(exits==creates && !active_thread);
    return 0;
}
