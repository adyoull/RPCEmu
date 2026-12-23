/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CORE_PROVIDER_H
#define CORE_PROVIDER_H
/* Discovery must be on the primary task. The version is in hundredths.
   Older providers can hang on forwarded OS_CallASWIR12. */
static inline int compatible_mwc(int number,const int *r) {
    return number>0 && r[0]>=2 && r[1]>=1 && r[1]<=3 && r[2]>0 &&
           (unsigned)r[6]<=1 && r[7]==number && r[8]>=1;
}
#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
static inline int discover_mwc(_kernel_swi_regs *r) {
    int n=0;
    *r=(_kernel_swi_regs){{0}};
    return !_swix(OS_SWINumberFromString,_IN(1)|_OUT(0),"MWC_Info",&n) &&
           !_kernel_swi(n,r,r) && compatible_mwc(n,r->r);
}
#endif
#endif
