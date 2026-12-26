/* SPDX-License-Identifier: GPL-2.0-or-later
 * Run each case in a fresh process, just like a new RPCEmu task. */
#include <assert.h>
#include <string.h>
#include "../core/provider.h"
typedef struct { int r[10]; } _kernel_swi_regs;
static const char *scenario;
static int probes,creates,exits,fault_word,forward_word;
static int version=118,level=16;
static void record(const char *s,...){(void)s;}
unsigned entry(unsigned arg){return arg;}
static int discover_mwc(_kernel_swi_regs *r){
    probes++;
    *r=(_kernel_swi_regs){{version,3,54000000,0,0,0,0,100,level,0}};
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
    case 113:
        assert(version>=124 && level>=17);
        if(!strcmp(scenario,"nofaultword"))return 1;
        fault_word=in->r[0];return 0;
    case 124:
        assert(fault_word && version>=124 && level>=17);
        if(!strcmp(scenario,"noforward"))return 1;
        forward_word=in->r[0];return 0;
    case 111:assert(!fault_word && !forward_word);exits++;return 0;
    default:assert(0);return 1;
    }
}
#include "../src/mwc_job.h"
int main(int argc,char **argv){
    assert(argc==2);scenario=argv[1];
    assert(select_job(0,10)==JOB_LOCAL && !probes && !creates);
    if(!strcmp(scenario,"notify") || !strcmp(scenario,"noforward") ||
       !strcmp(scenario,"nofaultword") || !strcmp(scenario,"legacy")){
        volatile unsigned word=0;
        if(strcmp(scenario,"legacy")){version=124;level=17;}
        for(int pass=0;pass<2;pass++){
            assert(select_job(1,10)==JOB_WORKER && !mwc_fault());
            assert(mwc_build==(unsigned)version && mwc_level==(unsigned)level);
            mwc_watch(&word);
            int watching=version==124 && strcmp(scenario,"nofaultword");
            assert(fault_word==(watching?(int)&fault_handle:0));
            assert(forward_word==(!strcmp(scenario,"notify")?(int)&word:0));
            assert(!mwc_fault());
            if(watching){fault_handle=42;assert(mwc_fault()==42);}
            stop_workers();
            assert(!mwc_fault() && !mwc_build && !mwc_level);
        }
    }else if(!strcmp(scenario,"retry")){
        scenario="refused";assert(select_job(1,10)==JOB_LOCAL);
        stop_workers();scenario="retry";version=124;level=17;
        assert(mwc_init() && select_job(1,10)==JOB_WORKER);
    }else if(!strcmp(scenario,"fault")){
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
