/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef NRPX_ACCESS_H
#define NRPX_ACCESS_H
#include <stdint.h>
#include <sys/time.h>
#include <sys/select.h>

/* Native Access transport. Only enabled by the machine's explicit choice. */
extern int net_share;
extern char net_peer[16];
extern unsigned access_sent, access_received, access_dropped;
const char *access_start(uint32_t guest);
void access_stop(void);
const char *access_status(void);
void access_select(int *maxfd,fd_set *rd);
void access_poll(fd_set *rd,int ready);
int access_tx(const uint8_t *frame,unsigned bytes);
unsigned net_room(void);
void slirp_output(void *ctx,const uint8_t *data,int n);
#endif
