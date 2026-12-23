/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RPC_PERFORMANCE_H
#define RPC_PERFORMANCE_H
enum { DESKTOP_FRIENDLY, BALANCED, MAXIMUM, ADAPTIVE };
/* Budget in host centiseconds. Keep non-null desktop events responsive.
 * Guest timer and interrupt checks run inside the budget as usual. */
static inline unsigned host_budget(unsigned mode,unsigned gap,int busy,int full) {
    if(busy || mode==DESKTOP_FRIENDLY)return 1;
    if(mode==MAXIMUM)return full?5:4;
    if(mode==ADAPTIVE)return gap>8?4:gap>3?3:full?2:1;
    return gap>3?2:1;
}
/* Skip presentation only. Accumulated damage is retained, and the last
 * update must appear even when a guest stops drawing or frames wrap. */
static inline int defer_present(unsigned mode,unsigned frames_since,
                                unsigned elapsed,unsigned gap,int busy){
    if(!mode || busy || elapsed>=10)return 0;
    unsigned interval=mode==1?(gap>=3?3:elapsed<2?2:1):mode;
    return frames_since<interval;
}
#endif
