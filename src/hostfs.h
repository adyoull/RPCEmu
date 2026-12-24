/*
 * $Id: hostfs.h,v 1.1 2005/07/27 21:34:34 mhowkins Exp $
 */

#ifndef HOSTFS_H
#define HOSTFS_H

//#include "armdefs.h"
#include "rpcemu.h"

#define ARCEM_SWI_CHUNK    0x56ac0
#define ARCEM_SWI_SHUTDOWN  (ARCEM_SWI_CHUNK + 0)
#define ARCEM_SWI_HOSTFS    (ARCEM_SWI_CHUNK + 1)
#define ARCEM_SWI_DEBUG     (ARCEM_SWI_CHUNK + 2)
//#define ARCEM_SWI_NANOSLEEP (ARCEM_SWI_CHUNK + 3)	/* Reserved */
#define ARCEM_SWI_NETWORK   (ARCEM_SWI_CHUNK + 4)

typedef uint32_t ARMword;
typedef struct {
  uint32_t *Reg;
} ARMul_State;


extern int hostfs_enabled, hostfs_skip;
extern unsigned hostfs_last_op,hostfs_last_reason,hostfs_last_error,hostfs_epoch;
extern unsigned hostfs_pending_cs,hostfs_elapsed_cs;
extern unsigned hostfs_registered, hostfs_calls, hostfs_read, hostfs_written, hostfs_errors;
extern void hostfs(ARMul_State *state);
extern void hostfs_init(void);
extern void hostfs_reset(void);

#define ARMul_LoadWordS(state, address) mem_read32(address)
#define ARMul_LoadByte(state, address) mem_read8(address)
#define ARMul_StoreWordS(state, address, data) mem_write32(address, data)
#define ARMul_StoreByte(state, address, data) mem_write8(address, data)

#endif
