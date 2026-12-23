/* SPDX-License-Identifier: GPL-2.0-or-later
 * Four equal synthetic workloads. Included only in the Wimp frontend.
 * One guest arithmetic iteration is five instructions. Each million
 * slots produces one complete 32-bit scanout and yields to the Wimp.
 */
#include "iomd.h"
enum { BOTH_W=640, BOTH_H=480, BOTH_PIXELS=BOTH_W*BOTH_H, BOTH_FRAMES=60 };
static unsigned phase,phase_start,native_before,pixels_before,runs_before;
static unsigned both_frames,both_reference,both_wall[4];
static const char *const both_names[]={"Standard","Native","NEON","Both"};
static int both_record(const char *s){
    FILE *f=fopen(APP "BothData","a");
    int ok=f && fprintf(f,"%s\n",s)>0;
    if(f && fclose(f))ok=0;
    if(!ok){
        _kernel_oserror e={0,"Cannot write BothData. Extract the application to a writable folder."};
        _swix(Wimp_ReportError,_INR(0,2),&e,1,"RPCEmu");
        quit=1;
    }
    return ok;
}
static void both_frame(unsigned number){
    /* Change one bar without charging the CPU for filling the entire
     * image. All 300 pages must still pass through VIDC on every frame. */
    for(unsigned y=0;y<BOTH_H;y++){
        unsigned index=y*BOTH_W;
        for(unsigned x=0;x<8;x++){
            if(number)vram[index+8*(number-1)+x]^=0x00606060u;
            vram[index+8*number+x]^=0x00606060u;
        }
    }
    memset(dirtybuffer,1,BOTH_PIXELS/1024);
    drawscr();
}
static int both_begin(void){
    int neon=phase>=2;
    native_enabled=phase&1;turbo=native_enabled?3:1;
    if(!vidc_set_neon(neon)){
        both_record("end status=FAIL reason=NEON_unavailable");return 0;
    }
    cpu_trial_init();
    for(unsigned y=0;y<BOTH_H;y++)for(unsigned x=0;x<BOTH_W;x++)
        vram[y*BOTH_W+x]=0xff000000u|((64+x/5)<<16)|((32+y/4)<<8)|(32+(x+y)/10);
    /* Same initial image and first bar in every phase. */
    both_frame(0);
    for(unsigned y=0;y<BOTH_H;y++)for(unsigned x=0;x<8;x++)
        vram[y*BOTH_W+x]^=0x00606060u;
    if(!frame || width!=BOTH_W || height!=BOTH_H){
        both_record("end status=FAIL reason=scanout");return 0;
    }
    snprintf(caption,sizeof caption,"RPCEmu %s   BenchBoth   %u/4   %s",VERSION,phase+1,both_names[phase]);
    if(active==display){
        int state[9]={active};
        if(!_swix(Wimp_GetWindowState,_IN(1),state))
            _swix(Wimp_ForceRedraw,_INR(0,4),-1,state[1],state[4],state[3],state[4]+48);
    }
    native_before=native_slots;pixels_before=vidc_neon_pixels;runs_before=vidc_neon_runs;
    both_frames=work_total=draw_total=wait_cs=0;
    phase_start=now();prevpoll=phase_start;
    stop_at=executed+(uint64_t)BOTH_FRAMES*1000000;
    return 1;
}
static int both_setup(void){
    if(!both_record("start build=" VERSION " test=BenchBoth slots=60000000 frames=60 mode=640x480x32"))return 0;
    start_trial_machine();
    live=1;mouse=0;
    writevidc20(0x83000000);writevidc20(0x84000000|BOTH_W);
    writevidc20(0x93000000);writevidc20(0x94000000|BOTH_H);
    writevidc20(0xe0000000|(6<<5));
    writevidc20(0x10000000);
    for(unsigned i=0;i<256;i++)writevidc20(i*0x010101u);
    iomd.vidinit=iomd.vidstart=0x02000000;
    iomd.vidend=iomd.vidstart+BOTH_PIXELS*4-2048;
    iomd.vidcr=0x20;
    resume_clock();
    if(!both_begin())return 0;
    viewer(0);unfocus();return 1;
}
static int both_finish(void){
    unsigned wall=now()-phase_start,hash=frame_hash();
    unsigned native=native_slots-native_before,pixels=vidc_neon_pixels-pixels_before;
    unsigned result=cpu_trial_result(),copies=vidc_neon_runs-runs_before;
    if(!phase)both_reference=hash;
    both_wall[phase]=wall;
    int ok=wall && !plot_errors && executed==stop_at && result==BOTH_FRAMES*200000u &&
        both_frames==BOTH_FRAMES && hash==both_reference &&
        (phase&1?native>0 && native<=BOTH_FRAMES*1000000u:native==0) &&
        (phase>=2?pixels==BOTH_FRAMES*BOTH_PIXELS && copies>0:!pixels && !copies);
    char line[360];
    snprintf(line,sizeof line,
        "phase mode=%s status=%s elapsed_cs=%u work_cs=%u wait_cs=%u paint_cs=%u "
        "frames=%u native_slots=%u neon_pixels=%u neon_copies=%u result=%u hash=%08lx errors=%d",
        both_names[phase],ok?"PASS":"FAIL",wall,work_total,wait_cs,draw_total,
        both_frames,native,pixels,copies,result,(unsigned long)hash,plot_errors);
    if(!both_record(line))return 0;
    if(!ok){both_record("end status=FAIL reason=workload");return 0;}
    if(++phase<4)return both_begin();
    snprintf(line,sizeof line,"end status=PASS standard_cs=%u both_cs=%u throughput_percent=%u",
             both_wall[0],wall,(both_wall[0]*100u+wall/2)/wall);
    both_record(line);return 0;
}
