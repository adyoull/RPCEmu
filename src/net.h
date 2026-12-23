/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef NRPX_NET_H
#define NRPX_NET_H
#include <stdint.h>
#define NET_SWI 0x56ac4u
extern unsigned net_registered,net_tx,net_rx,net_drops,net_errors;
extern uint8_t net_mac[6];
uint32_t net_address(void);
void net_reset(void);
void net_poll(void);
void net_swi(uint32_t *r);
void net_close(void);
#endif
