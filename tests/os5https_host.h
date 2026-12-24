/* SPDX-License-Identifier: GPL-2.0-or-later
 * The few RISC OS calls os5https.c makes, for tests/os5https.c. */
#ifndef OS5HTTPS_HOST_H
#define OS5HTTPS_HOST_H
typedef struct {int errnum;char errmess[252];} _kernel_oserror;
#define _IN(a) 0
#define _INR(a,b) 0
#define _OUT(a) 0
#define _RETURN(a) 0
#define OS_CLI 5
#define OS_ReadMonotonicTime 0x42
_kernel_oserror *_swix(int swi,unsigned mask,...);
int _swi(int swi,unsigned mask,...);
int __get_ro_socket(int fd);
#define SERVER "localhost"
#define PORT test_port
extern int test_port;
#endif
