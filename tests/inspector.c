/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include "inspector.h"
int main(void){
    InspectorSample s;
    InspectorData d;
    memset(&s,0,sizeof s);memset(&d,0,sizeof d);
    s.name="RO402";s.processor="StrongARM";s.speed="Native";s.translated=1;
    s.legacy=1;s.mode=3;s.pc=0x1234;s.reg[15]=0x123c;s.status=0xa0000000;
    s.host=2;s.shared=1;s.requested=1;s.fs_op=6;s.reason=8;s.fs_errors=2;s.last_error=0xbd;
    s.count=(InspectorCounts){1000,UINT32_MAX-10,UINT32_MAX-20,8,UINT32_MAX-100,0,1,0};
    inspect_format(&d,&s);
    char (*a)[INS_CHARS]=d.page[0],(*r)[INS_CHARS]=d.page[1];
    assert(!strcmp(inspector_labels[1][10],"LR / R15"));
    assert(strstr(a[2],"Sampling") && strstr(a[3],"fallback"));
    assert(strstr(a[5],"HostFS RW") && strstr(a[5],"Shared RO"));
    assert(strstr(a[7],"Rename") && strstr(a[10],"&BD"));
    assert(strstr(r[1],"00001234") && strstr(r[1],"26-bit Supervisor"));
    assert(strstr(r[2],"N 1") && strstr(r[2],"C 1") && strstr(r[10],"0000123C"));
    s.count.time+=50;s.count.slots+=50000000;s.count.native+=25000000;
    s.count.frames+=25;s.count.read+=1024;s.count.written+=2048;
    s.worker=1;s.cpu_core=2;s.mwc_build=124;s.network=1;s.network_ready=1;s.tx=543;
    inspect_format(&d,&s);
    assert(strstr(a[2],"100.0 M/s") && strstr(a[2],"50% generated ARM"));
    assert(strstr(a[3],"MWC core 2   v1.24") && strstr(a[4],"50 fps"));
    assert(strstr(a[6],"Read 2   Write 4") && strstr(a[9],"TX 543"));
    s.mwc_build=118;inspect_format(&d,&s);assert(strstr(a[3],"v1.18"));
    s.worker=0;inspect_format(&d,&s);assert(strstr(a[3],"fallback") && !strstr(a[3],"v1.18"));
    s.paused=1;inspect_format(&d,&s);assert(!strcmp(a[2],"Paused"));
    s.paused=0;s.count.time+=50;inspect_format(&d,&s);assert(strstr(a[2],"Sampling"));
    s.count.epoch++;s.count.time+=50;inspect_format(&d,&s);assert(strstr(a[2],"Sampling"));
    s.count.time+=501;inspect_format(&d,&s);assert(strstr(a[2],"Sampling"));
    puts("PASS inspector counters, registers, MWC, pause and reset");
    return 0;
}
