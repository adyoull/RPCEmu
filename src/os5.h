/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RPC_OS5_H
#define RPC_OS5_H
#include <stddef.h>
typedef unsigned char Byte5;
/* Return non-zero to continue. All callbacks execute in the host task. */
typedef int (*Progress5)(const char *phase,unsigned done,unsigned total);
typedef struct {
    int development,disc;
    const char *choices;
    Progress5 progress;
    char error[224],backup[96],version[16];
} Install5;
int os5_install(Install5 *);
Byte5 *os5_get(Install5 *,const char *path,size_t limit,size_t *length);
#endif
