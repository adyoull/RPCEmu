/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef NATIVE_PLATFORM_H
#define NATIVE_PLATFORM_H
#include "rpcemu.h"
typedef struct {
    uint32_t size, count, first, end;
    uint32_t next;
    char name[12];
    uint32_t width, height, left, right, image, mask, mode;
    uint32_t pixels[];
} Frame;
extern Frame *frame;
uint32_t *frame_resize(int x,int y);
extern int width,height,out_w,out_h,dirty_low,dirty_high;
extern unsigned updates, image_reads, frames, allocations;
extern uint64_t guest_ns, executed;
void guest_clock_resume(unsigned time,int realtime);
extern const char *image_path;
void start_machine(const char *romfile, const char *disc, unsigned mb, Model model, unsigned rate, unsigned video_mb);
void start_trial_machine(void);
void stop_machine(void);
void run_quantum(void);
void run_slice(void);
void report_error(const char *message);
void trace_line(const char *message);
void describe(char *s, size_t size);
uint32_t frame_hash(void);
#endif
