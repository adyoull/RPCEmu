/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "clock_follow.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    GuestClock c;
    unsigned start=~0u-5;
    for(unsigned rate=1;rate<=100;rate++){
        uint64_t ns=0;
        clock_anchor(&c,start,ns,1);
        for(unsigned j=0;j<rate*100;j++){
            uint64_t next=clock_advance(&c,start+j/(rate*10),ns,10000);
            assert(next>ns && next-ns<=2000000);
            ns=next;
        }
        assert(ns>=90000000 && ns<100000001);
        clock_anchor(&c,999999,ns,1);
        assert(clock_advance(&c,999999,ns,10000)==ns+10000);
        assert(clock_advance(&c,1001000,ns,10000)==ns+10000);
    }
    puts("PASS monotonic interpolation, wraparound, pause, stall and bounded catch-up");
}
