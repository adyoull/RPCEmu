/* SPDX-License-Identifier: GPL-2.0-or-later
 * Include the implementation to inject a data fault only after join. */
#include <stdio.h>
#include <stdlib.h>
#include <sched.h>
#include <assert.h>
#include "../core/worker.c"
int main(int argc,char **argv) {
    int r[10]={2,3,54000000,0,0,0,1,64,1};
    assert(compatible_mwc(64,r));
    for(int i=0;i<9;i++) {
        if(i>2 && i<6)continue;
        int save=r[i];
        r[i]=i==6?2:0;
        assert(!compatible_mwc(64,r));
        r[i]=save;
    }
    r[0]=1;assert(!compatible_mwc(64,r));
    r[0]=2;r[1]=4;assert(!compatible_mwc(64,r));
    unsigned rounds=argc>1?(unsigned)atoi(argv[1]):1000;
    /* Start near wrap to exercise both ring cursors and packet generation. */
    generation=UINT32_MAX/BLOCK_COUNT-3;
    publish(&shared.requests.head,UINT32_MAX-11u);
    publish(&shared.requests.tail,UINT32_MAX-11u);
    publish(&shared.replies.head,UINT32_MAX-50u);
    publish(&shared.replies.tail,UINT32_MAX-50u);
    unsigned partial=0,none=0,polls=0;
    for(unsigned i=0;i<rounds;i++){
        assert(launch_batch()==BUSY);
        uint32_t expected=batch_generation();
        assert(launch_batch()==BUSY && batch_generation()==expected);
        if(i%3==0)cancel_batch();
        if(i%3==1) {
            while(batch_progress()<13)sched_yield();
            cancel_batch();
        }
        enum RunState s;
        unsigned prev=0;
        while((s=poll_batch())==BUSY || s==VERIFYING) {
            unsigned n=batch_progress();
            assert(n>=prev && n<=BLOCK_COUNT);
            prev=n;polls++;
            sched_yield();
        }
        assert(s==(i%3==2?PASSED:CANCELLED));
        if(!batch_progress())none++;
        else if(batch_progress()<BLOCK_COUNT)partial++;
    }
    assert(launch_batch()==BUSY);
    while(poll_batch()==BUSY)sched_yield();
    assert(state==VERIFYING);
    if(argc>2) shared.replies.entries[acquire(&shared.replies.tail)&(DEPTH-1)].id-=BLOCK_COUNT;
    else shared.block[BLOCK_COUNT-1][BLOCK_WORDS-1]^=1;
    while(poll_batch()==VERIFYING){}
    assert(state==FAILED && launch_batch()==FAILED);
    printf("Verified %u joined batches, %u partial, %u untouched, %u polls, %s rejected\n",
           rounds,partial,none,polls,argc>2?"stale generation":"cache-line corruption");
    return 0;
}