/* SPDX-License-Identifier: GPL-2.0-or-later
 * Bounded, single-owner worker experiment. This is intentionally separate
 * from the emulator. Caller lives on the primary core until poll returns a
 * terminal state. The worker can always finish without a further poll. */
#ifndef RPC_WORKER_H
#define RPC_WORKER_H
#include <stdint.h>
enum RunState { IDLE, BUSY, VERIFYING, PASSED, CANCELLED, FALLBACK, FAILED, RETAIN };
enum { BLOCK_WORDS=1024, BLOCK_COUNT=64 };
/* A RETAIN result means that join failed. Do not close, retry or reclaim. */
enum RunState launch_batch(void);
enum RunState poll_batch(void);
void cancel_batch(void);
uint32_t batch_progress(void);
uint32_t batch_generation(void);
#endif
