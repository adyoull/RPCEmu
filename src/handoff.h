/* SPDX-License-Identifier: GPL-2.0-or-later
 * Shared guest state has one owner. Host services run synchronously on
 * core 0, while the calling worker (including its stack arguments) sleeps. */
#ifndef RPC_HANDOFF_H
#define RPC_HANDOFF_H
#if defined(__riscos__) && defined(RPCEMU_NEON_SWITCH)
typedef void (*HostAction)(void *);
extern void (*rpc_dispatch)(HostAction,void *);
#define HOST_VOID(name) static void send_##name(void *p){(void)p;name();}
#define HOST_ARG(name,type) static void send_##name(void *p){name((type)p);}
#define TO_HOST(name,p) do{if(rpc_dispatch){rpc_dispatch(send_##name,p);return;}}while(0)
#else
#define HOST_VOID(name)
#define HOST_ARG(name,type)
#define TO_HOST(name,p) ((void)0)
#endif
#endif
