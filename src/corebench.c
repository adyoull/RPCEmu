/* SPDX-License-Identifier: GPL-2.0-or-later
 * Isolated Wimp benchmark. The fixed guest arithmetic loop never touches
 * VRAM or devices, so core 0 can run the VIDC scanout in parallel. */
#include <kernel.h>
#include <swis.h>
#include <unixlib/local.h>
#include <stdarg.h>
#include "platform.h"
#include "hostfs.h"
#include "mem.h"
#include "vidc20.h"
#include "iomd.h"
int __riscosify_control=__RISCOSIFY_NO_PROCESS;
extern void cpu_trial_init(void),cpu_trial_step(void);
extern unsigned cpu_trial_result(void),native_slots;
extern int native_enabled;
static int task;
static unsigned now(void){return _swi(OS_ReadMonotonicTime,_RETURN(0));}
static void record(const char *fmt,...){
    FILE *f=fopen("<MRun$Dir>.BootData","a");
    if(!f){
        _kernel_oserror e={0,"Close BootData and run the test from a writable folder."};
        _swix(Wimp_ReportError,_INR(0,2),&e,1,"RPCEmu MWC");exit(1);
    }
    va_list ap;va_start(ap,fmt);vfprintf(f,fmt,ap);va_end(ap);
    fputc('\n',f);int failed=ferror(f);if(fclose(f)||failed)exit(1);
}
void trace_line(const char *s){(void)s;}
void report_error(const char *s){record("ERROR %s",s);}
/* GCCSDK APCS checks sl before entering large functions. Set its limit
 * into the committed stack and keep MWC's return stub in lr. */
extern unsigned entry(unsigned);
__asm__(".text\n.align 2\n.global entry\nentry:\n"
        "sub sl,sp,#262144\nadd sl,sl,#4096\nmov fp,#0\nb core_job\n");
#include "mwc_job.h"
static void finish(void){
    stop_workers();
    if(task)_swix(Wimp_CloseDown,_INR(0,1),task,0x4b534154);
}
static int events(int idle){
    int event,a[64];
    if(idle){
        if(_swix(Wimp_PollIdle,_INR(0,2)|_OUT(0),0,a,now()+1,&event))return 0;
    }else if(_swix(Wimp_Poll,_INR(0,1)|_OUT(0),0,a,&event))return 0;
    return !((event==17 || event==18) && a[4]==0);
}
enum { W=640,H=480,PIXELS=W*H,N=120 };
static void video(unsigned n){
    unsigned x=n*4;
    for(unsigned y=0;y<H;y++)vram[y*W+x]^=0x00606060;
    memset(dirtybuffer,1,PIXELS/1024);
    drawscr();
}
/* ROM test: no user machine, no storage devices, no networking. Fixed
 * RTC and one pre-committed video buffer, dedicated test objects only. */
#include "arm.h"
#include "keyboard.h"
static int boot_aux;
static unsigned boot_job(unsigned first,unsigned count){
    for(unsigned i=first;i<first+count;i++){
        if(i>=200 && i<232){
            static const uint8_t keys[]={0x23,0x24,0x1b,0x42,0x2c,0x44,0x4d,0x5a};
            uint8_t scan[]={keys[(i-200)/4],0};
            if(i%4==0)keyboard_key_press(scan);
            if(i%4==2)keyboard_key_release(scan);
        }
        for(unsigned j=0;j<100;j++)run_slice();
    }
    return (unsigned)executed;
}
static int boot_trial(const char *rom,int aux){
    enum { M=410 };
    boot_aux=aux;
    record("Boot start requested=%d idle=%d",!!aux,aux==1);
    hostfs_skip=1;native_enabled=1;
    start_machine(rom,NULL,32,Model_RPCSA110,30,2);
    if(!vidc_set_neon(1))return 0;
    /* Pre-map the private test framebuffer on core 0. */
    frame_resize(640,480);
    unsigned start=now(),polls=0,gap=0,previous=start;
    int where=select_job(aux,M);
    if(where==JOB_ERROR)return 0;
    if(where==JOB_LOCAL)aux=0;
    for(unsigned i=0;;i++){
        if(!aux)boot_job(i,1);
        if(!events(aux==1))return 0;
        unsigned tick=now();
        if(tick-previous>gap)gap=tick-previous;
        previous=tick;polls++;
        if(tick-start>18000)return 0;
        if(aux){
            int state=poll_job(M*1000000u);
            if(state<0)return 0;
            if(state)break;
        }else if(i==M-1)break;
    }
    unsigned wall=now()-start;
    record("Boot aux=%d requested=%d cs=%u polls=%u gap=%u pc=%08x slots=%u native=%u neon=%u frames=%u updates=%u w=%d h=%d hash=%08x core=%u ticks=%u,%u,%u",
        !!aux,!!boot_aux,wall,polls,gap,(unsigned)PC,(unsigned)executed,native_slots,vidc_neon_pixels,
        frames,updates,width,height,frame_hash(),times[4],times[20],times[22],times[24]);
    if(!wall || !frame || width!=640 || height!=480 || !native_slots ||
       !updates || executed!=M*1000000u)return 0;
    FILE *f=fopen(boot_aux?"<MRun$Dir>.WorkerPic":"<MRun$Dir>.Main","wb");
    if(!f)return 0;
    size_t written=fwrite(frame->pixels,4,W*H,f);
    return !fclose(f) && written==W*H;
}
unsigned core_job(unsigned count){
    if(boot_aux)return boot_job(0,count);
    for(unsigned i=0;i<count*500;i++)cpu_trial_step();
    return cpu_trial_result();
}
static unsigned reference[2];
static int trial(unsigned run,int aux,int graphics){
    cpu_trial_init();
    for(unsigned i=0;i<PIXELS;i++)vram[i]=0xff000000u|(i&0x00ffffffu);
    video(0);
    if(!frame || width!=W || height!=H)return 0;
    unsigned pixels=vidc_neon_pixels,native=native_slots,start=now(),polls=0;
    uint64_t before=executed;
    int requested=aux;
    aux=select_job(requested,N);
    if(aux==JOB_ERROR)return 0;
    int done=!aux;
    for(unsigned i=0;i<N || !done;i++){
        if(i<N){
            if(!aux)core_job(1);
            if(graphics)video(i+1);
        }
        if(!events(aux && i>=N) || now()-start>3000)return 0;
        polls++;
        if(!done && (done=poll_job(N*200000))<0)return 0;
    }
    unsigned wall=now()-start,hash=frame_hash(),result=cpu_trial_result();
    native=native_slots-native;pixels=vidc_neon_pixels-pixels;
    if(!run)reference[graphics]=hash;
    int ok=wall && hash==reference[graphics] && executed-before==N*1000000u &&
        native && result==N*200000u && pixels==(graphics?N*PIXELS:0);
    record("%s pass=%u video=%d aux=%d requested=%d cs=%u polls=%u result=%u hash=%08x native=%u neon=%u core=%u ticks=%u,%u,%u",
        ok?"PASS":"FAIL",run,graphics,aux,requested,wall,polls,result,hash,native,pixels,
        times[4],times[20],times[22],times[24]);
    return ok;
}
int main(int argc,char **argv){
    int messages[]={0};
    int single=argc==2 && !strcmp(argv[1],"single");
    if(argc!=1 && !single && argc!=3)return 2;
    if(_swix(Wimp_Initialise,_INR(0,3)|_OUT(1),380,0x4b534154,"RPCEmu MWC",messages,&task))return 1;
    atexit(finish);

    hostfs_skip=1;native_enabled=1;
    if(argc==3 && (!strcmp(argv[1],"main") || !strcmp(argv[1],"aux") || !strcmp(argv[1],"poll"))){
        int ok=boot_trial(argv[2],!strcmp(argv[1],"poll")?2:!strcmp(argv[1],"aux"));
        stop_workers();record("BOOT %s",ok?"PASS":"FAIL");return !ok;
    }
    if(argc==3)return 2;
    record("Start test 120M guest slots, 120 scanouts when video=1 single=%d",single);
    start_trial_machine();
    if(!vidc_set_neon(1)){record("FAIL NEON");return 1;}
    writevidc20(0x83000000);writevidc20(0x84000000|W);
    writevidc20(0x93000000);writevidc20(0x94000000|H);
    writevidc20(0xe0000000|(6<<5));writevidc20(0x10000000);
    for(unsigned i=0;i<256;i++)writevidc20(i*0x010101u);
    iomd.vidinit=iomd.vidstart=0x02000000;
    iomd.vidend=iomd.vidstart+PIXELS*4-2048;iomd.vidcr=0x20;
    cpu_trial_init();core_job(1); /* compile on core 0 before timing */
    for(unsigned run=0;run<3;run++)for(int video=0;video<=1;video++)
        for(int i=0;i<(single?1:2);i++)if(!trial(run,single?0:i^(run&1),video)){
            stop_workers();record("FAIL incomplete");return 1;
        }
    record("END PASS");return 0;
}
