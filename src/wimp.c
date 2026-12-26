/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native single-task Wimp frontend. Uses the GCCSDK SWI names. */
#include <kernel.h>
#include <stdarg.h>
#include <swis.h>
#include <unixlib/local.h>
#include "platform.h"
#include "ide.h"
#include "cdrom-iso.h"
#include "idle.h"
#include <strings.h>
#include "mem.h"
#define INPUT_WIMP 1
#include "input.h"
#include "input_trial.h"
#include "hostfs.h"
#include "share.h"
#include "present.h"
#include "vidc20.h"
#include "performance.h"

int __riscosify_control=__RISCOSIFY_NO_PROCESS;
#define TASK 0x4b534154
#define MAXPATH 512
#include "profile.h"
#include "net.h"
#include "access.h"
#include "guest_subnet.h"
#include "cmos.h"
#define P(x) ((int)(x))
extern int native_enabled;
extern unsigned native_slots,native_compiles,native26_slots;
extern unsigned timer_wait_slots,fill_slots,fill_bytes;
extern unsigned linked_slots,linked_calls;
extern unsigned native_ldm,native_stm,native_multi_words;
extern unsigned native_loads,native_stores,native_copy_slots,native_copy_bytes;
static int perf_mode=BALANCED,frame_skip,cpu_only,combined;
static unsigned deferred;
static unsigned wait_cs,work_total,draw_total;
extern void cpu_trial_init(void),cpu_trial_step(void);
extern unsigned cpu_trial_result(void);
static int benchmarking,plots,plot_errors,hold_frame;
static int multicore,desktop_test;
static unsigned held_at;
static int use_bands, soak, input_test, disc_test, host_test;
#define BENCH_END 540000000ULL
#define SOAK_END 5400000000ULL
static uint64_t stop_at=BENCH_END;
static int task, bar, settings, display, full, active, focused, live, quit;
static enum { GUEST_RUNNING, GUEST_PAUSED, PAUSED_ON_CLOSE } paused;
static int fit_display,scaled,fit_w,fit_h;
static int mode_w, mode_h, xe, ye;
static int primary_width,secondary_left,screen_target;
static char screen_label[24];
static int screen_number(const char *name){
    char value[12];
    int n,result=0;
    if(_swix(OS_ReadVarVal,_INR(0,4)|_OUT(2),name,value,sizeof value,0,3,&n)
        || n<1 || n>5)return -1;
    for(int i=0;i<n;i++){
        if(value[i]<'0' || value[i]>'9')return -1;
        result=result*10+value[i]-'0';
    }
    return result;
}
static View monitor(int target){
    return screen_view(mode_w,mode_h,primary_width,secondary_left,target);
}
static int read_layout(void){
    View old=monitor(SCREEN_PRIMARY);
    primary_width=screen_number("ScreenTwo$PrimaryWidth");
    secondary_left=screen_number("ScreenTwo$SecondaryLeft");
    View next=monitor(SCREEN_PRIMARY);
    return old.width!=next.width || old.x!=next.x;
}
static unsigned ticks, last_sample, start, polls, maxgap, prevpoll;
static uint64_t since, lastslots;
static unsigned hist[1001], slow, maxwork, maxdraw, draw_calls, maxoutside, returned_at;
static unsigned percentile(unsigned pct) {
    unsigned sum=0;
    for(unsigned i=0;i<sizeof hist/sizeof hist[0];i++){
        sum+=hist[i];
        if((uint64_t)sum*100 >= (uint64_t)polls*pct)return i;
    }
    return sizeof hist/sizeof hist[0]-1;
}
static char rom_field[MAXPATH]="<NRPX$Dir>.ROM", disc[MAXPATH], machine_rom[MAXPATH],machine_disc[MAXPATH];
static char caption[160]="RPCEmu", logbuf[256];
static int nat_enabled; /* 0 off, 1 NAT, 2 NAT plus Access */
static char peer_field[16];
static char net_label[40];
static int model=2,mb=32,video_mb=2,hz=30,mouse=2,turbo=0,checking;
enum { CHOICE_W=1104, CHOICE_H=916, MENU_COUNT=12, ARROW_BASE=21, SHADED=1<<22 };
static int menu[7+MENU_COUNT*6], info;
static int choices_open;
static void update_labels(void);
static char *labels[]={"ROM","HDD Image","Processor","RAM","Refresh","Pointer","Speed","Start","Save","Cancel","Window","VRAM"};
static char fields[21][64];


static uint32_t *presented;
static unsigned rect_plots,identical_plots;
static unsigned clock_reads,partial_plots,rows_saved;
static unsigned now(void);
#ifdef RPCEMU_NEON_SWITCH
#include "engine.h"
#else
static int worker_fault;
static unsigned worker_core,worker_slices,host_requests;
static int engine_active(void){return 0;}
static int engine_start(void){return 0;}
static void engine_close(void){}
static int engine_poll(int *a,int *b,unsigned c,uint64_t d){return 0;}
#endif
static void benchmark_log(const char *phase) {
    if(!benchmarking || combined)return;
    FILE *f=fopen(cpu_only?"<NRPX$Dir>.CPUData":"<NRPX$Dir>.BenchData","a");
    if(!f)return;
    char s[180];describe(s,sizeof s);
    fprintf(f,"%s %s elapsed_cs=%u polls=%u maxgap_cs=%u plots=%d errors=%d",
        phase,s,(unsigned)_swi(OS_ReadMonotonicTime,_RETURN(0))-start,polls,maxgap,plots,plot_errors);
    fprintf(f," p95_cs=%u p99_cs=%u over20ms=%u work_cs=%u draw_cs=%u outside_cs=%u redraws=%u",
            percentile(95),percentile(99),slow,maxwork,maxdraw,maxoutside,draw_calls);
#ifdef RPCEMU_NEON_SWITCH
    extern unsigned background_installs,straight_slots,straight_links,mul_blocks,split_frames;
    extern unsigned guest_centiseconds(void);
    fprintf(f," split=%u",split_frames);
    fprintf(f," guest_cs=%u guestmask=%u jitmask=%u vidmask=%u jitjobs=%u vidjobs=%u installs=%u straight=%u chains=%u mulblocks=%u",
            guest_centiseconds(),guest_mask,observe(&rpc_pool.lane[0].cores),
            observe(&rpc_pool.lane[1].cores),observe(&rpc_pool.lane[0].tasks),
            observe(&rpc_pool.lane[1].tasks),background_installs,straight_slots,straight_links,mul_blocks);
#endif
    fprintf(f," build=%s clocks=%u scans=%u keyprobes=%u",VERSION,clock_reads,key_scans,key_probes);
    extern unsigned loop_hits,loop_slots;
    fprintf(f," native=%u compiled=%u native26=%u",native_slots,native_compiles,native26_slots);
    fprintf(f," timer_wait=%u fill=%u fill_bytes=%u",timer_wait_slots,fill_slots,fill_bytes);
    fprintf(f," linked=%u linked_calls=%u",linked_slots,linked_calls);
    fprintf(f," ldm=%u stm=%u multi_words=%u",native_ldm,native_stm,native_multi_words);
    fprintf(f," direct_loads=%u stores=%u copy_slots=%u copy_bytes=%u",native_loads,native_stores,native_copy_slots,native_copy_bytes);
    fprintf(f," loops=%u decoded=%u idle=%u idleblocks=%u hddcalls=%u",loop_hits,loop_slots,idle_calls,idle_blocks,image_read_calls);
    fprintf(f," deferred=%u",deferred);
    fprintf(f," rects=%u unchanged=%u",rect_plots,identical_plots);
    fprintf(f," partial=%u rows_saved=%u",partial_plots,rows_saved);
    extern unsigned loop_branches,loop_rounds,spin_slots;
    fprintf(f," catalogue=%u",catalogue_calls);
    fprintf(f," spin=%u",spin_slots);
    fprintf(f," branches=%u rounds=%u",loop_branches,loop_rounds);
    fprintf(f," wait_cs=%u core_cs=%u paint_cs=%u",wait_cs,work_total,draw_total);
    if(cpu_only)fprintf(f," result=%u",cpu_trial_result());
    if(!strcmp(phase,"start"))
        fprintf(f," test=%s",cpu_only?(native_enabled?"cpujit":"cpu"):host_test?"host":disc_test?"disc":input_test?"input":soak?"soak":native_enabled?"native":use_bands?"bands":"full");
    if(!strcmp(phase,"end"))fprintf(f," hash=%08lx",(unsigned long)frame_hash());
    if(desktop_test)fprintf(f," requested=%d mwc=%d core=%u slices=%u requests=%u registered=%u calls=%u fault=%d fsread=%u fserrors=%u net=%u neon=%d",
        multicore,engine_active(),worker_core,worker_slices,host_requests,hostfs_registered,hostfs_calls,worker_fault,hostfs_read,hostfs_errors,net_registered,vidc_using_neon());
    if(host_test)fprintf(f," registered=%u calls=%u bytes=%u written=%u fserrors=%u",
        hostfs_registered,hostfs_calls,hostfs_read,hostfs_written,hostfs_errors);
    fputc(10,f);fclose(f);
}
static unsigned now(void) {clock_reads++;return (unsigned)_swi(OS_ReadMonotonicTime,_RETURN(0));}
void trace_line(const char *s) {
    if(checking) fputs(s,stdout);
    snprintf(logbuf,sizeof logbuf,"%s",s);
}
void report_error(const char *s) {
    _kernel_oserror err;
    err.errnum=0;
    snprintf(err.errmess,sizeof err.errmess,"%s",s);
    if(benchmarking)benchmark_log(s);
    else if(checking || !task) fprintf(stderr,"%s\n",s);
    else _swix(Wimp_ReportError,_INR(0,2),&err,1,"RPCEmu");
}
static void must(_kernel_oserror *err) {
    if(err) fatal("%s",err->errmess);
}
/* Keep the Wimp default in shape 1 intact. Only reprogram shape 2,
 * using an all-zero 16x16 two-bit sprite and leaving the palette alone. */
static int pointer_hidden;
static int host_pointer(int hide){
    static uint32_t blank[4+11+16]={
        sizeof blank,1,16,sizeof blank,44+16*4,0x626c616e,0x6b,0,
        0,15,0,31,44,44,1
    };
    if(hide==pointer_hidden)return 1;
    _kernel_oserror *err=_swix(OS_SpriteOp,_INR(0,5),512+36,blank,blank+4,
                                hide?0x22:0x31,0,0);
    if(err){
        if(!hide && !_swix(Wimp_SpriteOp,_IN(0)|_INR(2,5),36,"ptr_default",0x31,0,0)){
            pointer_hidden=0;
            return 1;
        }
        return 0;
    }
    pointer_hidden=hide;
    return 1;
}
/* OS_Word 21 coordinates are signed little-endian halfwords at
 * odd offsets. Never access them through unaligned ARM pointers. */
static int captured,wait_buttons,return_x,return_y;
static Rect cage;
static void put_coord(unsigned char *p,int n) {
    p[0]=(unsigned char)n;
    p[1]=(unsigned char)((unsigned)n>>8);
}
static int get_coord(const unsigned char *p) {
    return (int16_t)(p[0]|((unsigned)p[1]<<8));
}
static int mouse_box(Rect b) {
    unsigned char block[9]={1};
    put_coord(block+1,b.x0);put_coord(block+3,b.y0);
    put_coord(block+5,b.x1);put_coord(block+7,b.y1);
    return !_swix(OS_Word,_INR(0,1),21,block);
}
static int move_host(int x,int y) {
    unsigned char block[5]={3};
    put_coord(block+1,x);put_coord(block+3,y);
    return !_swix(OS_Word,_INR(0,1),21,block);
}
static int read_host(int *x,int *y) {
    unsigned char block[8]={4};
    if(_swix(OS_Word,_INR(0,1),21,block))return 0;
    *x=get_coord(block+1);*y=get_coord(block+3);
    return 1;
}
static int centre_host(void) {
    int x=(cage.x0+cage.x1)/2,y=(cage.y0+cage.y1)/2;
    if(!move_host(x,y))return 0;
    /* Account for host pixel rounding. Warping is never guest motion. */
    if(!read_host(&last_x,&last_y))return 0;
    tracking=1;
    return last_x>=cage.x0 && last_x<=cage.x1 &&
           last_y>=cage.y0 && last_y<=cage.y1;
}
static void drop_capture(void) {
    if(captured){
        Rect desktop={0,0,mode_w-1,mode_h-1};
        mouse_box(desktop);
        move_host(bounded(return_x,0,mode_w-1),bounded(return_y,0,mode_h-1));
        captured=0;
        tracking=0;
        mouse_state(0);
    }
    host_pointer(0);
}
static int bind_capture(void) {
    int state[9]={active};
    if(_swix(Wimp_GetWindowState,_IN(1),state) || !(state[8]&(1<<16)) ||
       !grab_rect(mode_w,mode_h,state,&cage) || !mouse_box(cage))return 0;
    captured=1;
    if(!centre_host()){drop_capture();return 0;}
    host_pointer(mouse==2);
    return 1;
}
static void sample_capture(void) {
    if(!captured)return;
    int p[6],x,y;
    if(_swix(Wimp_GetPointerInfo,_IN(1),p) || !read_host(&x,&y)){
        drop_capture();return;
    }
    if(!(p[2]&7))wait_buttons=0;
    pointer_sample(1,x,y,wait_buttons?0:p[2]);
    /* Leave space for continued travel in all directions, including
     * after very fast motion that hits a boundary between Wimp polls. */
    if(near_edge(cage,x,y) && (!mouse_box(cage) || !centre_host()))
        drop_capture();
}
static void shutdown(void) {
    engine_close();
    free(presented);presented=NULL;
    drop_capture();
    if(live && !benchmarking && !worker_fault){
        savecmos();
        if(cmos_failed)report_error("CMOS could not be saved. Check the machine folder.");
    }
    iso_close();ide_close_image();
    net_close();
    profile_unlock();
    if(task) { _swix(Wimp_CloseDown,_INR(0,1),task,TASK); task=0; }
}
static void read_mode(void) {
    int x,y;
    must(_swix(OS_ReadModeVariable,_INR(0,1)|_OUT(2),-1,4,&xe));
    must(_swix(OS_ReadModeVariable,_INR(0,1)|_OUT(2),-1,5,&ye));
    must(_swix(OS_ReadModeVariable,_INR(0,1)|_OUT(2),-1,11,&x));
    must(_swix(OS_ReadModeVariable,_INR(0,1)|_OUT(2),-1,12,&y));
    mode_w=(x+1)<<xe; mode_h=(y+1)<<ye;
    read_layout();
}
static int new_window(char *title,int size,int w,int h,int kind) {
    int a[22]={0},handle;
    a[2]=w; a[3]=h; a[6]=-1;
    a[7]=kind==4?0x84000012:kind==2?0x80000000:kind==1?0x87000012:kind==3?0xaf00c002:0xff000002;
    a[8]=kind==2?0x070702ff:(kind==1 || kind==4)?0x01070207:0x07070207;
    a[9]=0x000c0301;
    a[11]=-h; a[12]=w;
    a[14]=0x13d; a[15]=3<<12; a[16]=1;
    a[17]=(128<<16)|256; a[18]=P(title); a[19]=-1; a[20]=size;
    must(_swix(Wimp_CreateWindow,_IN(1)|_OUT(0),a,&handle));
    return handle;
}
static void show(int handle,int w,int h) {
    read_layout();
    View home=monitor(SCREEN_PRIMARY);
    int x=home.x+(home.width-w)/2,y=(mode_h-h)/2;
    int open[8]={handle,x,y,x+w,y+h,0,0,-1};
    must(_swix(Wimp_OpenWindow,_IN(1),open));
}
static void close_win(int w){_swix(Wimp_CloseWindow,_IN(1),&w);}
static int create_icon(int win,int l,int b,int r,int t,int flags,char *name,int capacity) {
    int a[9]={win,l,b,r,t,flags,0,0,0},i;
    if(capacity) {a[5]|=256; a[6]=P(name);a[7]=-1;a[8]=capacity;}
    else snprintf((char *)&a[6],12,"%s",name);
    must(_swix(Wimp_CreateIcon,_IN(1)|_OUT(0),a,&i));
    return i;
}
static char machine_label[NAME_SIZE],new_name[NAME_SIZE],share_label[80];
static int creating,name_caption;
static int new_machine(void);
static int write_box,allow_write,write_touched;
static int shared_box,allow_shared,shared_touched;
static int protect_box,image_readonly;
static int cd_box,cd_field,cd_eject,cd_enabled;
static char cd_path[MAXPATH];
static int neon_box,neon_choice;
static int multicore_box;
#ifdef RPCEMU_NEON_SWITCH
static int install5_box;
#endif
static void read_permission(void){
    allow_write=live ? (hostfs_enabled && share_writable) : profile_type(profile.allow)==1;
    allow_shared=live ? (hostfs_enabled && shared_writable) : profile_shared_writable();
    shared_touched=write_touched=0;
}
/* Only change a flag explicitly edited by the user, with the machine locked.
 * Preserve non-empty, hand-made flags when switching back to read-only. */
static int set_permission(const char *flag,const char *suffix,int enabled){
    int type=profile_type(flag);
    if(type==0 && enabled){
        if(!profile_write(flag,"",0))return 0;
    }else if(type==1 && !enabled){
        FILE *f=fopen(flag,"rb");
        if(!f)return 0;
        int empty=fgetc(f)==EOF && !ferror(f);
        if(fclose(f))return 0;
        if(empty){
            if(remove(flag))return 0;
        }else{
            char backup[80];
            snprintf(backup,sizeof backup,"%s%s",profile.dir,suffix);
            if(profile_type(backup)!=0 || rename(flag,backup))return 0;
        }
    }else if(type!=enabled)return 0;
    if(profile_type(flag)!=enabled)return 0;
    return 1;
}
static int commit_permission(void){
    /* Revoke access first. Never touch an unedited or inherited flag. */
    for(int grant=0;grant<=1;grant++){
        if(write_touched && allow_write==grant){
            if(!set_permission(profile.allow,"WriteOff",grant))return 0;
            write_touched=0;
        }
        if(shared_touched && allow_shared==grant){
            /* SharedRO records an opt-out, the reverse of AllowWrite. */
            if(!set_permission(profile.shared_ro,"SharedBak",!grant))return 0;
            shared_touched=0;
        }
    }
    return 1;
}
static char machines[MACHINE_LIMIT][NAME_SIZE];
static int machine_count,machine_menu[7+(MACHINE_LIMIT+1)*6],picking;
/* Display fields keep the historical handles. Their popup icons are
 * adjacent in the work area and contiguous in the icon table. */
typedef struct {
    int field, *value, count;
    const char *title;
    int values[5];
    const char *items[5];
} Choice;
static const Choice options[]={
    {12,NULL,0,"Machine",{0},{NULL}},
    {2,&model,3,"Processor",{0,1,2},{"ARM610","ARM710","StrongARM"}},
    {3,&mb,5,"RAM",{16,32,64,128,256},{"16 MB","32 MB","64 MB","128 MB","256 MB"}},
    {11,&video_mb,2,"VRAM",{2,8},{"2 MB","8 MB"}},
    {4,&hz,3,"Refresh",{15,30,50},{"15 Hz","30 Hz","50 Hz"}},
    {6,&turbo,4,"Speed",{0,1,2,3},{"Timed","Unlimited","Timed + idle","Native trial"}},
    {16,&nat_enabled,3,"Network",{0,1,2},{"Off","NAT","NAT + ShareFS"}},
    {5,&mouse,3,"Pointer",{0,2,1},{"Off","Capture - hide host","Capture - show host"}},
    {10,&scaled,2,"Window",{0,1},{"1:1 pixels","Fit window"}},
    {18,&screen_target,3,"Full screen",{SCREEN_SECONDARY,SCREEN_PRIMARY,SCREEN_DESKTOP},
        {"HDMI1 (auto)","HDMI0","Desktop"}},
    {19,&perf_mode,4,"Tuning",{DESKTOP_FRIENDLY,BALANCED,MAXIMUM,ADAPTIVE},
        {"Desktop friendly","Balanced","Maximum","Adaptive"}},
    {20,&frame_skip,4,"Frame skip",{0,1,2,3},{"Off","Adaptive","Every second","Every third"}}
};
enum { NOPTIONS=sizeof options/sizeof *options };
static int option_index(int icon){
    if(icon>=ARROW_BASE && icon<ARROW_BASE+NOPTIONS)return icon-ARROW_BASE;
    for(int j=0;j<NOPTIONS;j++)if(options[j].field==icon)return j;
    return -1;
}
static int choice_enabled(int field){
    if(field==18)return monitor(SCREEN_PRIMARY).width!=mode_w;
    return field!=12 || !live;
}
static struct {
    char machine[NAME_SIZE],rom[MAXPATH],image[MAXPATH],peer[sizeof peer_field];
    int value[NOPTIONS],readonly,neon,multi,cd;
    char iso[MAXPATH];
} previous;
static void remember_choices(void){
    strcpy(previous.machine,profile.name);strcpy(previous.rom,rom_field);
    previous.readonly=image_readonly;previous.neon=neon_choice;previous.multi=multicore;
    previous.cd=cd_enabled;strcpy(previous.iso,cd_path);
    strcpy(previous.image,disc);strcpy(previous.peer,peer_field);
    for(int j=1;j<NOPTIONS;j++)previous.value[j]=*options[j].value;
}
static void trim(char *s) {
    while(*s && (unsigned char)*s>=32)s++;
    *s=0;
}
static void default_choices(void){
    screen_target=SCREEN_SECONDARY;
    perf_mode=BALANCED;frame_skip=0;neon_choice=multicore=0;
    model=2;mb=32;video_mb=2;hz=30;mouse=2;turbo=scaled=nat_enabled=0;
    peer_field[0]=0;
    image_readonly=0;
    rom_field[0]=disc[0]=cd_path[0]=0;cd_enabled=0;
}
static void load_choices(void) {
    creating=0;
    read_permission();
    default_choices();
    strcpy(rom_field,profile.rom);
    FILE *f=fopen(profile.choices,"r");
    if(!f)return;
    int m,r,h,p,t,fit=0,v=2,nat=0,screen=0,ro=0,perf=BALANCED,skip=0,neon=0,multi=0;
    char buf[80],a[MAXPATH+2],b[MAXPATH+2];
    if(fgets(buf,sizeof buf,f) && sscanf(buf,"%d%d%d%d%d%d%d%d%d%d%d%d%d%d",&m,&r,&h,&p,&t,&fit,&v,&nat,&screen,&ro,&perf,&skip,&neon,&multi)>=5 &&
       m>=0 && m<=2 && (r==16||r==32||r==64||r==128||r==256) && (h==15||h==30||h==50) &&
       fgets(a,sizeof a,f) && fgets(b,sizeof b,f)){
        trim(a);trim(b);
        if(strlen(a)<MAXPATH && strlen(b)<MAXPATH){
            strcpy(rom_field,a);strcpy(disc,b);model=m;mb=r;hz=h;mouse=(p>=0 && p<=2)?p:1;
            image_readonly=!!ro;
            neon_choice=neon==1 && vidc_neon_available();
            multicore=multi==1;
            perf_mode=perf>=0 && perf<=3?perf:BALANCED;
            frame_skip=skip>=0 && skip<=3?skip:0;
            if(screen==SCREEN_PRIMARY || screen==SCREEN_DESKTOP)screen_target=screen;
            turbo=t>=0 && t<=3?t:0;scaled=fit==1;video_mb=v==8?8:2;nat_enabled=nat==2?2:nat==1;
            if(fgets(buf,sizeof buf,f)){
                trim(buf);
                if(strlen(buf)<sizeof peer_field)strcpy(peer_field,buf);
                else if(nat_enabled==2)nat_enabled=1;
            }
            if(fgets(a,sizeof a,f)){
                trim(a);
                if(!strcmp(a,"CD 1") && fgets(a,sizeof a,f)){
                    trim(a);
                    if(strlen(a)<sizeof cd_path){cd_enabled=1;strcpy(cd_path,a);}
                }
            }
        }
    }
    fclose(f);
}
static void restore_choice(void) {
    char s[32];
    FILE *f=fopen(APP "LastVM","r");
    if(f){
        if(fgets(s,sizeof s,f)){trim(s);profile_select(s);}
        fclose(f);
    }
    load_choices();
}
static int format_choices(char *buf,size_t size,const char *rom){
    trim(cd_path);
    return snprintf(buf,size,"%d %d %d %d %d %d %d %d %d %d %d %d %d %d\n%s\n%s\n%s\nCD %d\n%s\n",
                   model,mb,hz,mouse,turbo,scaled,video_mb,nat_enabled,screen_target,image_readonly,perf_mode,frame_skip,neon_choice,multicore,rom,disc,peer_field,cd_enabled,cd_enabled?cd_path:"");
}
static int distinct_files(const char *first,const char *second);
static int check_cd(int mount){
    trim(cd_path);
    if(!cd_enabled)return 1;
    if(*cd_path && *disc && !distinct_files(cd_path,disc)){
        report_error("Choose separate files for the ISO and HDD image.");return 0;
    }
    if(live && !strcmp(cd_path,config.isoname))return 1;
    if(live && !ide_cd_idle()){
        report_error("The guest is reading the CD. Try again once it finishes.");return 0;
    }
    if(!iso_open(cd_path)){
        report_error("Cannot open this CD. Choose a readable ISO 9660 image with 2048-byte sectors.");return 0;
    }
    if(!live && !mount)iso_close();
    return 1;
}
static int save_choices(void) {
    if(!check_cd(0))return 0;
    if(creating && !new_machine())return 0;
    char buf[3*MAXPATH+160];
    trim(rom_field);trim(disc);
    int n=format_choices(buf,sizeof buf,rom_field);
    if(!live && !profile_lock()){
        report_error("Machine in use or folder not writable.");return 0;
    }
    int ok=n>0 && (size_t)n<sizeof buf && profile_write(profile.choices,buf,n);
    int permission_ok=!ok || live || commit_permission();
    if(!live)profile_unlock();
    if(!permission_ok){report_error("Drive access could not be saved. Check AllowWrite, SharedRO, WriteOff and SharedBak.");return 0;}
    if(!ok){report_error("Could not save Choices in the selected machine.");return 0;}
    if(!profile_write(APP "LastVM",profile.name,strlen(profile.name))){
        report_error("Saved Choices but could not remember the last machine.");return 0;
    }
    return 1;
}
static void refresh_picker(void) {
    strcpy(machine_label,creating?"New...":profile.name);
    if(creating)strcpy(share_label,"New machine");
    else snprintf(share_label,sizeof share_label,"%s%s",!strcmp(profile.name,"Default")?"HostFS":profile.share+strlen(MACHINES SEP),
        profile_type(profile.share)!=2?" (off)":"");
    if(!creating && !strcmp(profile.name,"Default") && !profile_type(profile.share) && profile_type(APP "Share")==2)
        strcpy(share_label,"Rename Share");
    if(settings){
        const int icons[]={0,1,12,13,15,17,cd_field};
        for(unsigned i=0;i<sizeof icons/sizeof *icons;i++){
            int a[4]={settings,icons[i],0,0};
            _swix(Wimp_SetIconState,_IN(1),a);
        }
    }
}
static void resume_clock(void);
static int control(int win,int l,int b,int r,int t,int flags,const char *text,int len,const char *validation){
    int a[9]={win,l,b,r,t,flags|256,P(text),validation?P(validation):-1,
              len?len:(int)strlen(text)+1},id;
    must(_swix(Wimp_CreateIcon,_IN(1)|_OUT(0),a,&id));
    return id;
}
static void shade_icon(int i,int shaded){
    int a[4]={settings,i,shaded?SHADED:0,SHADED};
    must(_swix(Wimp_SetIconState,_IN(1),a));
}
static void show_permission(void){
    int selected=1<<21;
    int flags[4]={settings,write_box,(allow_write?selected:0)|(live?SHADED:0),selected|SHADED};
    must(_swix(Wimp_SetIconState,_IN(1),flags));
    flags[1]=shared_box;
    flags[2]=(allow_shared?selected:0)|(live?SHADED:0);
    must(_swix(Wimp_SetIconState,_IN(1),flags));
    flags[1]=cd_box;
    flags[2]=(cd_enabled?selected:0)|(live?SHADED:0);
    must(_swix(Wimp_SetIconState,_IN(1),flags));
    shade_icon(cd_field,live && !cd_enabled);
    shade_icon(cd_eject,live && !cd_enabled);
    flags[1]=protect_box;
    flags[2]=(image_readonly?selected:0)|(live?SHADED:0);
    must(_swix(Wimp_SetIconState,_IN(1),flags));
    flags[1]=multicore_box;
    flags[2]=(multicore?selected:0)|(live?SHADED:0);
    must(_swix(Wimp_SetIconState,_IN(1),flags));
    flags[1]=neon_box;
    flags[2]=(neon_choice?selected:0)|(vidc_neon_available()?0:SHADED);
    must(_swix(Wimp_SetIconState,_IN(1),flags));
}
static int apply_neon(int enabled){
    if(!vidc_set_neon(enabled)){
        report_error("Cannot activate NEON graphics. Check VFPSupport or leave Use NEON unticked.");
        return 0;
    }
    return 1;
}
static int screen_caption;
static void update_labels(void){
    int extended=choice_enabled(18);
    strcpy(screen_label,!extended?"Single display":screen_target==SCREEN_SECONDARY?
           "HDMI1 (auto)":screen_target==SCREEN_PRIMARY?"HDMI0":"Desktop");
    if(nat_enabled==1){
        char addr[16];guest_subnet_format(net_address(),addr,sizeof addr);
        snprintf(net_label,sizeof net_label,"NAT  %s",addr);
    }else strcpy(net_label,nat_enabled?"NAT + ShareFS":"Off");
    for(int j=1;j<NOPTIONS;j++){
        const Choice *o=options+j;
        if(o->field>=12 && o->field<19)continue;
        for(int n=0;n<o->count;n++)
            if(o->values[n]==*o->value)strcpy(fields[o->field],o->items[n]);
    }
    if(!settings)return;
    for(int j=0;j<NOPTIONS;j++){
        int field=options[j].field;
        shade_icon(field,!choice_enabled(field));
        shade_icon(ARROW_BASE+j,!choice_enabled(field));
    }
    show_permission();
    shade_icon(screen_caption,!extended);
#ifdef RPCEMU_NEON_SWITCH
    shade_icon(install5_box,live);
#endif
    shade_icon(name_caption,!creating);
    shade_icon(13,!creating);shade_icon(14,!creating);
}
static void label(int win,int l,int b,int r,const char *text){
    control(win,l,b,r,b+52,0x17000211,text,0,NULL);
}
static void make_info(void){
    static char title[]="About this program";
    static const char *names[]={"Name","Purpose","Authors","Port by","Version"};
    static const char *values[]={"RPCEmu Extended","Risc PC emulator for RISC OS",
        "S. Walker, P. Howkins,","RISCOSbits",VERSION " (26 Dec 2026)"};
    enum { value_left=164, value_right=value_left+472 };
    info=new_window(title,sizeof title,value_right+12,352,4);
    for(int i=0;i<5;i++){
        int b=-64-60*i-(i>=2?36:0);
        label(info,12,b+(i==2?18:0),value_left-16,names[i]);
        if(i==2){
            control(info,value_left,b,value_right,b+88,0x1700003d,"",0,"R2");
            control(info,value_left+6,b+44,value_right-6,b+80,0x17000019,values[i],0,NULL);
            control(info,value_left+6,b+8,value_right-6,b+44,0x17000019,"M. Howkins, A.Timmins",0,NULL);
        }else control(info,value_left,b,value_right,b+52,0x1700003d,values[i],0,"R2");
    }
}
static void make_settings(void){
    static char title[]="RPCEmu choices";
    static const struct {int l,b,r;} box[]={
#ifdef RPCEMU_NEON_SWITCH
        {196,-200,804},{196,-264,844},
#else
        {196,-200,1080},{196,-264,844},
#endif
        {196,-408,444},{196,-472,444},{196,-600,444},{704,-536,1028},
        {196,-664,444},{912,-892,1088},{536,-884,696},{720,-884,880},
        {704,-600,1028},{196,-536,444},{196,-72,444},{704,-72,924},
        {940,-72,1080},{196,-136,534},{704,-408,1028},{704,-472,980},
        {704,-664,1028},{196,-728,444},{704,-728,1028}
    };
    update_labels();
    settings=new_window(title,sizeof title,CHOICE_W,CHOICE_H,1);
    for(int i=0;i<ARROW_BASE;i++){
        const char *s=NULL,*v="R2";
        int size=0,flags=0x17003035,h=52;
        if(i==0 || i==1){
            s=i?disc:rom_field;size=MAXPATH;flags=0x1700f035;v="R2;Kta;Pptr_write";
        }else if(i==13 || i==17){
            s=i==13?new_name:peer_field;size=i==13?NAME_SIZE:sizeof peer_field;
            flags=0x0700f035;v="Kta;Pptr_write";
        }else if(i==14 || (i>=7 && i<=9)){
            s=i==14?"New":labels[i];flags=0x1700303d;
            v=i==7?"R6,3":"R5,3";if(i==7)h=68;
        }else if(i==15){
            s=share_label;size=sizeof share_label;flags=0x17000035;
        }else if(i==16){s=net_label;size=sizeof net_label;}
        else if(i==18){s=screen_label;size=sizeof screen_label;}
        else if(i==12){s=machine_label;size=NAME_SIZE;}
        else {s=fields[i];size=64;}
        if(control(settings,box[i].l,box[i].b,box[i].r,box[i].b+h,flags,s,size,v)!=i)
            fatal("Unexpected Choices icon handle");
    }
    for(int j=0;j<NOPTIONS;j++){
        int i=options[j].field,x=box[i].r+8,y=box[i].b+4;
        if(control(settings,x,y,x+44,y+44,0x0700301b,"",1,"R5;Sgright,pgright")!=ARROW_BASE+j)
            fatal("Unexpected popup handle");
    }
#ifdef RPCEMU_NEON_SWITCH
    install5_box=control(settings,820,-200,1080,-148,0x1700303d,"Install OS 5...",0,"R5,3");
#endif
    cd_box=control(settings,12,-328,192,-276,0x17003013,"CD-ROM",0,"Soptoff,opton");
    cd_field=control(settings,196,-328,892,-276,0x1700f035,cd_path,MAXPATH,"R2;Kta;Pptr_write");
    cd_eject=control(settings,908,-328,1080,-276,0x1700303d,"Eject",0,"R5,3");
    multicore_box=control(settings,704,-800,1080,-748,0x17003013,"Use multicore",0,"Soptoff,opton");
    neon_box=control(settings,196,-800,500,-748,0x17003013,"Use NEON",0,"Soptoff,opton");
    protect_box=control(settings,868,-264,1080,-212,0x17003013,"Read only",0,"Soptoff,opton");
    write_box=control(settings,548,-136,808,-84,0x17003013,"HostFS writes",0,"Soptoff,opton");
    shared_box=control(settings,824,-136,1092,-84,0x17003013,"Shared Drive",0,"Soptoff,opton");
    for(int i=0;i<ARROW_BASE;i++){
        if((i>=7 && i<=9) || i==14)continue;
        int left=box[i].l;
        const char *s=i==13?"Name":i==15?"HostFS":i==17?"Relay IP":
                       i<2?labels[i]:options[option_index(i)].title;
        if(i==13 || i==18){
            int caption=control(settings,i==13?552:496,box[i].b,left-16,box[i].b+52,0x17000211,s,0,NULL);
            if(i==13)name_caption=caption;else screen_caption=caption;
        }else label(settings,left==704?496:12,box[i].b,left-16,s);
    }
    refresh_picker();update_labels();
    make_info();
}
static void cancel_choices(void){
    if(choices_open){
        if(!live && strcmp(previous.machine,profile.name) && !profile_select(previous.machine)){
            report_error("Could not restore the previous machine.");return;
        }
        int old_speed=turbo;
        for(int j=1;j<NOPTIONS;j++)*options[j].value=previous.value[j];
        if(turbo!=old_speed && live)resume_clock();
        image_readonly=previous.readonly;
        neon_choice=previous.neon;multicore=previous.multi;
        if(live && !apply_neon(neon_choice))neon_choice=vidc_using_neon();
        strcpy(rom_field,previous.rom);strcpy(disc,previous.image);
        cd_enabled=previous.cd;strcpy(cd_path,previous.iso);
        strcpy(peer_field,previous.peer);new_name[0]=0;creating=0;
        read_permission();
        choices_open=0;
    }
    close_win(settings);
}
static void load_picker(void) {
    new_name[0]=0;
    _swix(Wimp_SetCaretPosition,_INR(0,5),-1,-1,0,0,0,0);
    load_choices();
    refresh_picker();
    update_labels();
}
static void pick_machine(int i) {
    picking=0;
    if(live || i<0 || i>machine_count)return;
    if(i==machine_count){
        /* The current profile stays untouched until the draft has a valid name. */
        if(!creating){
            creating=1;
            new_name[0]=0;
            allow_write=write_touched=shared_touched=0;
            allow_shared=1;
            default_choices();
            refresh_picker();update_labels();
        }
        _swix(Wimp_SetCaretPosition,_INR(0,5),settings,13,0,0,-1,strlen(new_name));
        return;
    }
    if(!creating && !strcmp(machines[i],profile.name))return;
    if(!profile_select(machines[i])){report_error("Cannot open machine folder.");return;}
    load_picker();
}
static int new_machine(void) {
    if(live || !creating)return 0;
    trim(new_name);trim(rom_field);
    if(!profile_name(new_name)){
        report_error("Enter a new name of 1 to 10 letters, digits, hyphens or underscores. Default is reserved.");return 0;
    }
    if(!profile_create(new_name)){
        report_error("Could not create the machine. Check its name is unused and the application folder is writable.");return 0;
    }
    creating=0;new_name[0]=0;
    _swix(Wimp_SetCaretPosition,_INR(0,5),settings,-1,0,0,1<<25,0);
    if(!*rom_field)strcpy(rom_field,profile.rom);
    int ok=1;
    if(write_touched || shared_touched){
        int locked=profile_lock();
        ok=locked && commit_permission();
        if(locked)profile_unlock();
    }
    refresh_picker();update_labels();
    if(!ok)report_error("Machine created, but drive access could not be saved. Check both write settings.");
    return ok;
}
static void menu_item(int *entry,const char *text,int flags,int submenu,int shaded){
    entry[0]=flags;entry[1]=submenu;
    entry[2]=0x07000101|(shaded?SHADED:0);
    entry[3]=P(text);entry[4]=-1;entry[5]=strlen(text)+1;
}
static void popup(int icon){
    int j=option_index(icon);
    if(j<0)return;
    const Choice *o=options+j;
    if(o->field==18){read_layout();update_labels();}
    if(!choice_enabled(o->field))return;
    int count=o->count;
    if(!o->value){
        count=machine_count=profile_list(machines);
        if(count<1){report_error("Cannot list Machines. Check the folder and the 63 machine limit.");return;}
        count++; /* New... follows the existing machines. */
    }
    int *m=machine_menu;
    memset(m,0,sizeof machine_menu);
    strcpy((char *)m,o->title);
    m[3]=0x00070207;m[4]=216;m[5]=44;
    for(int i=0;i<count;i++){
        int add=!o->value && i==machine_count;
        const char *s=o->value?o->items[i]:add?"New...":machines[i];
        int tick=o->value?o->values[i]==*o->value:add?creating:!creating && !strcmp(s,profile.name);
        int w=16*(int)strlen(s)+32;
        if(w>m[4])m[4]=w;
        int separator=!o->value && i==machine_count-1;
        menu_item(m+7+6*i,s,(i==count-1?128:0)|(separator?2:0)|tick,-1,add && machine_count>=MACHINE_LIMIT);
    }
    int state[9]={settings},arrow[10]={settings,ARROW_BASE+j};
    must(_swix(Wimp_GetWindowState,_IN(1),state));
    must(_swix(Wimp_GetIconState,_IN(1),arrow));
    picking=j+1;
    must(_swix(Wimp_CreateMenu,_INR(1,3),m,state[1]-state[5]+arrow[4],
               state[4]-state[6]+arrow[5]));
}
static void select_value(int j,int item){
    if(j<0 || j>=NOPTIONS || item<0)return;
    const Choice *o=options+j;
    if(!choice_enabled(o->field))return;
    if(!o->value){pick_machine(item);return;}
    if(item>=o->count)return;
    int changed=o->field==6 && *o->value!=o->values[item];
    *o->value=o->values[item];
    if(changed && live)resume_clock();
    update_labels();
}
#include "inspect_wimp.h"
static const int menu_actions[MENU_COUNT]={9,10,1,INS_ACTION,0,2,3,4,5,6,7,8};
static int menu_x,menu_top;
static void show_menu(int x){
    const char *items[MENU_COUNT]={"Info","Help...","Choices...","Inspector...","Show","Start",
         paused?"Resume":"Pause","Reset","Stop",active==full?"Window":"Full screen","Release","Quit"};
    picking=0;
    strcpy((char *)menu,"RPCEmu");menu[3]=0x00070207;menu[4]=240;menu[5]=44;menu[6]=0;
    menu_x=x-64;menu_top=96+MENU_COUNT*menu[5];
    for(int i=0;i<MENU_COUNT;i++){
        int n=menu_actions[i],separator=i==1 || i==3 || i==8 || i==10;
        int flags=(i==MENU_COUNT-1?128:0)|(separator?2:0);
        if(n==INS_ACTION && inspector.open)flags|=1;
        if(separator)menu_top+=24;
        menu_item(menu+7+i*6,items[i],flags,i==0?info:-1,!live && ((n!=1 && n!=2 && n<8) || n==INS_ACTION));
    }
    must(_swix(Wimp_CreateMenu,_INR(1,3),menu,menu_x,menu_top));
}
static void focus(void) {
    if(!paused && live && !_swix(Wimp_SetCaretPosition,_INR(0,5),active,-1,0,0,1<<25,0))
        focused=1;
}
/* Only an actual reopen cancels a close-induced pause. A resize must
 * neither steal focus nor restart the clock of a running guest. */
static void view_opened(int window,int take_focus){
    if(!live || window!=active)return;
    if(paused==PAUSED_ON_CLOSE){
        paused=GUEST_RUNNING;
        resume_clock();
        take_focus=1;
    }
    if(take_focus)focus();
}
static void unfocus(void) {
    drop_capture();
    if(focused){release_input();focused=0;_swix(Wimp_SetCaretPosition,_INR(0,5),-1,-1,0,0,0,0);}
}
static int view_w,view_h;
static int layout_view(int preserve) {
    int state[9]={active};
    int old=preserve && !_swix(Wimp_GetWindowState,_IN(1),state) && (state[8]&(1<<16));
    int w=frame?width:640,h=frame?height:480;
    View v=monitor(screen_target);
    if(active!=full){
        /* Start on the primary. Preserve a user's drag across the seam
         * when a running guest subsequently changes resolution. */
        View home=monitor(old?SCREEN_DESKTOP:SCREEN_PRIMARY);
        if(!desktop_view(home.width,mode_h,1<<xe,1<<ye,w,h,
                         old,state[1],state[4],&v))return 0;
        v.x+=home.x;
    }
    int extent[4]={0,active==full?-mode_h:-(h<<ye),active==full?v.width:w<<xe,0};
    if(active==fit_display){
         extent[1]=-8192;extent[2]=8192;
         fit_w=v.width;fit_h=v.height;
     }
     int open[8]={active,v.x,v.y,v.x+v.width,v.y+v.height,0,0,old?state[7]:-1};
    must(_swix(Wimp_SetExtent,_INR(0,1),active,extent));
    must(_swix(Wimp_OpenWindow,_IN(1),open));
    view_w=w;view_h=h;
    if(captured && !bind_capture())drop_capture();
    return 1;
}
static void viewer(int wide) {
    read_layout();
    drop_capture();
    int next=wide?full:scaled?fit_display:display;
     if(active && active!=next)close_win(active);
     active=next;
    if(layout_view(0))view_opened(active,1);
}
/* The sprite origin follows work-area scrolling, not the viewport.
 * Wimp clips the native-size plot to its visible rectangles. */
static int image_view(int *a,View *v) {
    if(a[0]==full || a[0]==fit_display)return fit_view(a[1],a[2],a[3]-a[1],a[4]-a[2],out_w,out_h,v);
    v->width=width<<xe;v->height=height<<ye;
    v->x=a[1]-a[5];v->y=a[4]-a[6]-v->height;
    return width>0 && height>0;
}
static void paint(int *a,int update){
     int more;
     if(update)must(_swix(Wimp_UpdateWindow,_IN(1)|_OUT(0),a,&more));
     else must(_swix(Wimp_RedrawWindow,_IN(1)|_OUT(0),a,&more));
    _kernel_oserror *err=NULL;
    while(more){
        if(a[0]==active && frame && out_w>0 && out_h>0 && !err) {
            View v;
            if(image_view(a,&v)) {
                int scale[4]={v.width>>xe,v.height>>ye,width,height};
                if(scale[0] && scale[1]){
                    plots++;
                    err=_swix(OS_SpriteOp,_INR(0,7),512+52,frame,&frame->next,
                              v.x,v.y,0,scale,0);
                }
            }
        }
        must(_swix(Wimp_GetRectangle,_IN(1)|_OUT(0),a,&more));
    }
    if(err) {unfocus();plot_errors++;paused=GUEST_PAUSED; report_error("Sprite plotting failed. Try a 32 bpp desktop.");}
}
static int valid(const char *path,int isrom) {
    FILE *f=fopen(path,"rb");
    if(!f) return 0;
    unsigned char header[23];
    if(isrom && fread(header,1,sizeof header,f)==sizeof header && !memcmp(header,"SQSH",4)){
        unsigned size=header[4]|((unsigned)header[5]<<8)|((unsigned)header[6]<<16)|((unsigned)header[7]<<24);
        fclose(f);
        return size>=2097152 && size<=8388608 && !(size%2097152) &&
               header[20]==0x1f && header[21]==0x9d && header[22]==0x8c;
    }
    long n=fseek(f,0,SEEK_END)?-1:ftell(f); fclose(f);
    return isrom?(n>=2097152 && n<=8388608 && !(n%2097152)):(n>=4096 && !(n%512));
}
static unsigned io_start;
static void resume_clock(void){
    start=now();since=executed;prevpoll=start;io_start=hostfs_elapsed_cs;
    guest_clock_resume(start,(!benchmarking || desktop_test) && (turbo==1 || turbo==3));
}
static uint64_t due_at(unsigned time) {
    /* Timed mode must not run extra CPU slots to catch up with the
     * same host file time that the IOMD timer has already received. */
    unsigned elapsed=time-start,io=hostfs_elapsed_cs-io_start;
    return since+((uint64_t)(elapsed>io?elapsed-io:0)+1)*200000u;
}
/* Resolve variables such as <NRPX$Dir> before allowing writes so the
 * same ROM cannot be attached as its own hard disc under another spelling. */
static int separate_media(void){return distinct_files(rom_field,disc);}
static int distinct_files(const char *first,const char *second){
    char rom[MAXPATH*2],hdd[MAXPATH*2];
    if(!strcasecmp(first,second))return 0;
    memset(rom,0xff,sizeof rom);memset(hdd,0xff,sizeof hdd);
    _kernel_oserror *err=_swix(OS_FSControl,_INR(0,5),37,first,rom,0,0,sizeof rom);
    if(!err)err=_swix(OS_FSControl,_INR(0,5),37,second,hdd,0,0,sizeof hdd);
    if(err){rpclog("Image path check: %s\n",err->errmess);return 0;}
    return *rom && *hdd && memchr(rom,0,sizeof rom) && memchr(hdd,0,sizeof hdd) &&
           strcasecmp(rom,hdd);
}
#ifdef RPCEMU_NEON_SWITCH
#include "os5_wimp.h"
#endif
static void boot(void){
    trim(rom_field);trim(disc);
    if(!valid(rom_field,1)) {report_error("Choose a raw or Squash Risc PC ROM expanding to 2, 4, 6 or 8 MB.");return;}
    if(!live && *disc && !valid(disc,0)) {report_error("Cannot read the HDD image as whole 512 byte sectors.");return;}
    if(!live && *disc && !image_readonly && !separate_media()){
        report_error("Choose separate files for the ROM and HDD image.");return;
    }
    if(creating && !new_machine())return;
    if(live && (nat_enabled!=(config.network_type==NetworkType_NAT?1+net_share:0)||(net_share && strcmp(net_peer,peer_field))||strcmp(machine_rom,rom_field)||strcmp(machine_disc,disc)||mb!=config.mem_size||video_mb!=config.vram_size||model!=(int)machine.model)){
        report_error("Choose Stop from the iconbar menu before changing machine or media.");return;
    }
    if(live && !check_cd(1))return;
    if(!live){
        if(!apply_neon(neon_choice))return;
        if(!benchmarking){
            if(strcmp(profile.name,"Default") && profile_type(profile.share)!=2){
                report_error("This machine is missing its HostFS directory.");return;
            }
            if(!profile_lock()){
                report_error("Cannot start. Machine in use or folder not writable.");return;
            }
            unsigned char check[256];
            if(profile_load(check)<0){
                profile_unlock();
                report_error("Cannot load CMOS. Check for a damaged file or an unfinished CMOSOld or CMOSNew save.");
                return;
            }
            if(*disc && !ide_open_image(disc,!image_readonly)){
                profile_unlock();
                report_error(image_readonly?"Cannot open the HDD image.":
                    "Cannot open the HDD image for writing. Check access, close other users or tick Read only.");
                return;
            }
            if(!check_cd(1)){ide_close_image();profile_unlock();return;}
            if(!commit_permission()){
                iso_close();ide_close_image();
                profile_unlock();
                report_error("Cannot change drive access. Check AllowWrite, SharedRO, WriteOff and SharedBak.");
                return;
            }
        }
        strcpy(machine_rom,rom_field);strcpy(machine_disc,disc);
        net_share=nat_enabled==2;
        strcpy(net_peer,peer_field);
        config.network_type=nat_enabled?NetworkType_NAT:NetworkType_Off;
        config.cdromenabled=cd_enabled && !benchmarking;
        start_machine(machine_rom,machine_disc,mb,model,hz,video_mb);
        if(multicore && !engine_start())trace_line("Multicore unavailable. Running on core 0.");
        live=1;
        if(!benchmarking){savecmos();if(cmos_failed)report_error("Could not save machine CMOS.");}
    }
    config.refresh=hz;paused=GUEST_RUNNING;
    resume_clock(); choices_open=0;close_win(settings); if(!cpu_only)viewer(0);
}
/* The event loop has parked the CPU before dispatching a menu selection.
 * Keep the machine intact if the final CMOS save fails. */
static int stop_session(void){
    if(!live)return 0;
    if(!benchmarking){
        savecmos();
        if(cmos_failed){
            report_error("Could not save CMOS. The machine is still open. Check its folder and try again.");
            if(!paused)resume_clock();
            return 0;
        }
    }
    engine_close();
    unfocus();
    if(inspector.open)inspect_close();
    inspector.data.valid=0;
    if(active)close_win(active);
    active=0;
    live=0;
    paused=GUEST_RUNNING;
    stop_machine();
    profile_unlock();
    free(presented);presented=NULL;
    for(unsigned i=0;i<sizeof keys/sizeof *keys;i++)keys[i].down=0;
    reserved_breaks=releasing=tap_key=tracking=old_buttons=wait_buttons=0;
    worker_core=worker_slices=host_requests=0;
    native_slots=native26_slots=native_compiles=0;
    net_tx=net_rx=net_errors=net_drops=0;
    image_writes=image_read_calls=plots=plot_errors=0;
    ticks=lastslots=since=0;
    view_w=view_h=fit_w=fit_h=0;
    machine_rom[0]=machine_disc[0]=0;
    strcpy(caption,"RPCEmu");
    picking=choices_open=0;
    load_picker();
    return 1;
}
#ifdef RPCEMU_SWITCH_TEST
static int switch_answer;
#endif
static int confirm_stop(void){
    _kernel_oserror question={0};
    int answer=0;
    snprintf(question.errmess,sizeof question.errmess,
        "Stop %s and return to Choices? Unsaved work in the guest will be lost.",profile.name);
    drop_capture();
#ifdef RPCEMU_SWITCH_TEST
    answer=switch_answer;
#else
    if(_swix(Wimp_ReportError,_INR(0,2)|_OUT(1),&question,7,"RPCEmu",&answer))answer=0;
#endif
    if(answer!=1){
        if(!paused)resume_clock();
        return 0;
    }
    return 1;
}
enum { CLOSE_VIEW_ACTION=12 };
static void action(int n) {
    if(combined){if(n==8 || n==5 || n==CLOSE_VIEW_ACTION)quit=1;return;}
    if(cpu_only && n!=8 && n!=9 && n!=10)return;
    switch(n) {
    case 1:
        unfocus();
        if(!choices_open){if(live)strcpy(cd_path,config.isoname);read_permission();remember_choices();choices_open=1;}
        show(settings,CHOICE_W,CHOICE_H);refresh_picker();update_labels();
        _swix(Wimp_SetCaretPosition,_INR(0,5),settings,-1,0,0,1<<25,0);
        return;
    case 9:must(_swix(Wimp_CreateMenu,_INR(1,3),info,menu_x+260,menu_top));return;
    case 10:must(_swix(Wimp_StartTask,_IN(0),"Filer_Run " APP "!Help"));return;
    case INS_ACTION:inspect_toggle();return;
    case 2: boot();return;
    case 8: quit=1;return;
    }
    if(!live)return;
    switch(n){
    case 0:viewer(0);break;
    case 3:
        if(paused){paused=GUEST_RUNNING;resume_clock();focus();}
        else {paused=GUEST_PAUSED;unfocus();}
        break;
    case 4:unfocus();inspector.data.valid=0;resetrpc();paused=GUEST_RUNNING;resume_clock();viewer(0);break;
    case 5:
        if(confirm_stop() && stop_session())action(1);
        break;
    case CLOSE_VIEW_ACTION:
        unfocus();
        if(!paused)paused=PAUSED_ON_CLOSE;
        close_win(active);
        break;
    case 6:viewer(active!=full);break;
    case 7:
        unfocus();
        /* Let the user return to the host without moving the guest
         * off the second screen. Alt+F still returns to a window. */
        if(active==full && (screen_target!=SCREEN_SECONDARY ||
                            monitor(screen_target).width==mode_w)){
            viewer(0);unfocus();
        }
        break;
    }
}
static void click(int *a){
    int b=a[2],w=a[3],i=a[4];
    if(w==-2 && i==bar){
        if(b==2)show_menu(a[0]);else action(live&&b==4?0:1);
    } else if(inspector.open && w==inspector.window){
        if(b==1 || b==4)inspect_click(i);
    } else if(w==settings){
        if(b!=1 && b!=4)return;
#ifdef RPCEMU_NEON_SWITCH
        if(i==install5_box){wizard_open();return;}
#endif
        if(i==cd_box){if(!live)cd_enabled=!cd_enabled;show_permission();return;}
        if(i==cd_eject){
            if(live && !ide_cd_idle()){report_error("Wait for the CD read to finish.");return;}
            if(live){iso_close();previous.iso[0]=0;}
            cd_path[0]=0;refresh_picker();return;
        }
        if(i==multicore_box){
            if(!live)multicore=!multicore;
            show_permission();return;
        }
        if(i==neon_box){
            if(vidc_neon_available() && (!live || apply_neon(!neon_choice)))
                neon_choice=!neon_choice;
            show_permission();
            return;
        }
        if(i==protect_box){
            if(!live){image_readonly=!image_readonly;show_permission();}
            return;
        }
        if(i==shared_box){
            if(!live){allow_shared=!allow_shared;shared_touched=1;show_permission();}
            return;
        }
        if(i==write_box){
            if(!live){allow_write=!allow_write;write_touched=1;show_permission();}
            return;
        }
        if(option_index(i)>=0){popup(i);return;}
        switch(i){
        case 7:boot();break;
        case 8:if(save_choices())remember_choices();break;
        case 9:cancel_choices();break;
        case 14:new_machine();break;
        }
    } else if(w==active && i==-1 && live && !paused && !benchmarking){
         if(!focused)focus();
         if(!captured && mouse && focused){
             return_x=a[0];return_y=a[1];wait_buttons=1;
             if(!bind_capture())report_error("Unable to capture the mouse in this window.");
         } else if(captured && !wait_buttons)mouse_state(b&7);
     }
}
static void menu_selection(int item){
    int j=picking-1;
    picking=0;
    if(j>=0)select_value(j,item);
    else if(item>=0 && item<MENU_COUNT)action(menu_actions[item]);
}
/* Exercise real Wimp windows in -check, without starting a guest. */
static int check_pause(void){
    int icon[]={0,0,4,-2,bar};
    live=1;
    viewer(0);
    action(CLOSE_VIEW_ACTION);
    view_opened(settings,0);
    int ok=paused==PAUSED_ON_CLOSE && !focused;
    click(icon);
    ok=ok && !paused;
    action(3); /* Manual Pause survives close and Show. */
    action(CLOSE_VIEW_ACTION);
    action(0);
    ok=ok && paused==GUEST_PAUSED && !focused;
    action(3);
    ok=ok && !paused;
    unfocus();
    close_win(active);
    live=0;
    paused=GUEST_RUNNING;
    return ok;
}
static void screen_change(void){
    update_labels();
    drop_capture();
    int state[9]={active};
    if(live && !_swix(Wimp_GetWindowState,_IN(1),state) && (state[8]&(1<<16))){
        layout_view(1);
        if(active==full)must(_swix(Wimp_ForceRedraw,_INR(0,4),active,0,-mode_h,mode_w,0));
    }
    int choices[9]={settings};
    if(!_swix(Wimp_GetWindowState,_IN(1),choices) && (choices[8]&(1<<16)))
        show(settings,CHOICE_W,CHOICE_H);
}
static void message(int *a){
    if(!a[4]) {quit=1;return;}
    if(a[4]==0x400c1){
         read_mode();screen_change();
         return;
     }
    if(a[4]!=3 || a[0]<48 || a[0]>256 || !memchr(&a[11],0,a[0]-44)) return;
    int i=a[6];
    if(a[5]==-2 && i==bar)i=0;
    else if(a[5]!=settings || (i!=0 && i!=1 && i!=cd_field))return;
    if(i==cd_field && live && !cd_enabled){report_error("Enable CD-ROM before starting the machine.");return;}
    if(!choices_open)action(1);
    if(i==cd_field){cd_enabled=1;show_permission();}
    strcpy(i==cd_field?cd_path:i?disc:rom_field,(char *)&a[11]);
    int state[4]={settings,i,0,0};_swix(Wimp_SetIconState,_IN(1),state);
    a[3]=a[2];a[4]=4;
    _swix(Wimp_SendMessage,_INR(0,2),17,a,a[1]);
    action(1);
}
static void toggle_fullscreen(void){
    int locked=captured;
    release_input();
    action(6);
    if(locked && focused && !bind_capture())drop_capture();
}
static int release_shortcut(unsigned event_key) {
     if((key_down(1) && key_down(105)) || event_key==0x1ab || (key_down(2) && (key_down(73) || key_down(60)))){
         action(7);
         return 1;
     }
     return 0;
 }
#include "both.h"
/* Timed integration test through the same live viewer and event loop. */
static uint64_t desktop_limit(void){
    if(executed<200000000u)return 200000000u;
    if(executed<232000000u)return (executed/1000000u+1)*1000000u;
    return stop_at;
}
static void desktop_input(void){
    if(executed<200000000u || executed>=232000000u || executed%1000000u)return;
    unsigned i=(unsigned)(executed/1000000u)-200;
    static const uint8_t key[]={0x23,0x24,0x1b,0x42,0x2c,0x44,0x4d,0x5a};
    uint8_t scan[]={key[i/4],0};
    if(i%4==0)keyboard_key_press(scan);
    if(i%4==2)keyboard_key_release(scan);
}
 static void service(unsigned event_key,int busy){
    /* Side changes do not necessarily cause Message_ModeChange. */
    static unsigned checked;
    unsigned stamp=now();
    if(!benchmarking && stamp-checked>=100){
        checked=stamp;
        if(read_layout())screen_change();
    }
    if(!live)return;
    config.cpu_idle=turbo==2;
    native_enabled=turbo==3;
    unsigned time=stamp, gap=time-prevpoll;
    if(gap>maxgap) maxgap=gap;
    prevpoll=time;polls++;
    hist[gap>=1000?1000:gap]++;
    if(gap>2) slow++;
    if(releasing)release_input();
    if(!releasing && !benchmarking && focused && !paused && (event_key || time!=last_sample)){
        last_sample=time;
        if(!release_shortcut(event_key)){
             if(sample_keyboard(event_key))toggle_fullscreen();
             else sample_capture();
         }
    }
    if(!paused && !engine_active()){
        uint64_t due=desktop_test?desktop_limit():due_at(time);
        unsigned end=time;
        /* Keep the 200-slot device and 10,000-slot timer boundaries.
         * Only batch the host clock reads. Back off on slow desktops. */
        static unsigned stride=1;
        unsigned batch=stride;
        /* On busy desktops the interval before getting the CPU back
         * can dwarf a centisecond. Allow one extra tick in that case
         * only. Events and normal desktops retain the short budget. */
        unsigned budget=host_budget(perf_mode,gap,busy,active==full);
        unsigned begin=now();end=begin;
        int unlimited=!desktop_test && (turbo==1 || turbo==3);
        for(int i=0;i<1000 && (unlimited || executed<due);i++) {
            if(host_test && executed%1000000==0)host_input(executed);
            if((input_test || disc_test) && executed>=520000000 && executed%1000000==0)trial_input(executed,disc_test);
            if(combined){
                cpu_trial_step();
                if(!(executed%1000000u)){
                    both_frame(both_frames++);end=now();break;
                }
            }else if(cpu_only)cpu_trial_step();else run_quantum();
            if(--batch && i<999 && !(benchmarking && executed>=stop_at) &&
               (unlimited || executed<due))continue;
            end=now();
            if(end-begin>=budget || (benchmarking && executed>=stop_at)){
                if(end-begin>budget && stride>1)stride>>=1;
                else if(i>=11 && stride<4)stride<<=1;
                break;
            }
            batch=stride;
        }
        work_total+=end-begin;
        if(end-begin>maxwork)maxwork=end-begin;
    }
    if(frame && active==display && !paused && (width!=view_w || height!=view_h))
         layout_view(1);
     static int last_w,last_h,last_width,last_height;
     static unsigned last_alloc,last_frame,last_paint;
     int pending=frame && dirty_high>dirty_low && !paused;
     int defer=pending && last_alloc==allocations && out_w==last_w && out_h==last_h &&
         defer_present(frame_skip,frames-last_frame,time-last_paint,gap,busy);
     if(defer)deferred++;
     if(pending && !defer){
        last_frame=frames;last_paint=time;
        Rect region={0,active==display?-(height<<ye):-8192,active==display?width<<xe:8192,0};
        int resized=last_width!=width || last_height!=height || allocations!=last_alloc;
        int same=!resized && out_w==last_w && out_h==last_h;
        int changed=1;
        Rect box={0,dirty_low,width,dirty_high};
        if(use_bands && resized){
            free(presented);
            presented=malloc((size_t)width*height*sizeof *presented);
            last_width=width;last_height=height;last_alloc=allocations;
        }
        if(use_bands && presented){
            if(!same)memcpy(presented,frame->pixels,(size_t)width*height*sizeof *presented);
            else changed=changed_pixels(presented,frame->pixels,width,dirty_low,dirty_high,&box);
        }
        if(changed && use_bands && same && 4*(box.x1-box.x0)*(box.y1-box.y0)<3*width*height && xe>=0 && xe<=5 && ye>=0 && ye<=5){
            int state[9]={active};
            View v;
            if(!_swix(Wimp_GetWindowState,_IN(1),state) && (state[8]&(1<<16)) &&
               image_view(state,&v)){
                 v.x+=state[5]-state[1];v.y+=state[6]-state[4];
                 if(pixel_damage(v,width,height,box,1<<xe,1<<ye,&region)){
                     if(box.x1-box.x0<width)rect_plots++;
                     partial_plots++;
                     rows_saved+=height-(box.y1-box.y0);
                 }
             }
         }
         /* Preserve the previous frame until the sprite replaces it.
          * Clear letterbox margins once if guest geometry has changed. */
         if(!changed)identical_plots++;
         else if(out_w!=last_w || out_h!=last_h){
             must(_swix(Wimp_ForceRedraw,_INR(0,4),active,0,active==display?-(height<<ye):-8192,active==display?width<<xe:8192,0));
             last_w=out_w;last_h=out_h;
         }else{
             int block[11]={active,region.x0,region.y0,region.x1,region.y1};
             unsigned begin=now();
             paint(block,1);
             draw_calls++;
             unsigned cost=now()-begin;
             draw_total+=cost;if(cost>maxdraw)maxdraw=cost;
         }
        dirty_low=height;dirty_high=0;
    }
    if(!combined && time-ticks>=(benchmarking?100u:200u)) {
        char before[sizeof caption];strcpy(before,caption);
        char where[24]="";
        if(multicore){
            if(engine_active() && worker_core)snprintf(where,sizeof where,"  MWC core %u",worker_core);
            else strcpy(where,engine_active()?"  MWC":"  Core 0");
        }
        uint64_t slots=executed/10000;
        unsigned rate=(unsigned)((slots-lastslots)*10/(time-ticks));
        snprintf(caption,sizeof caption,"RPCEmu " VERSION " %s%s%s  %u.%u M/s  %dx%d  %s  %s  %s",profile.name,where,config.network_type==NetworkType_NAT?access_status():"",rate/10,rate%10,width,height,
            hostfs_enabled?(share_writable?"HostFS RW":"HostFS RO"):"HostFS off",
            hostfs_enabled && shared_online?(shared_writable?"Shared RW":"Shared RO"):"Shared off",
            paused?"Paused":captured?"Ctrl+End releases":mouse?"Click to capture":"Mouse off");
        if(!benchmarking && strcmp(before,caption) && (active==display || active==fit_display)) {
            int state[9]={active};
            if(!_swix(Wimp_GetWindowState,_IN(1),state) && (state[8]&(1<<16)))
                _swix(Wimp_ForceRedraw,_INR(0,4),-1,state[1],state[4],state[3],state[4]+48);
        }
        if(benchmarking && polls && time/1000!=ticks/1000) {
            if(!held_at) benchmark_log("run");
        }
        ticks=time;lastslots=slots;
    }
}
/* Explicit diagnostic for a disposable Wimp session. No ROM required. */
/* A lab can supply ScreenExt's two variables on a single desktop. The
 * windows, caret, pointer bounds and updates still use the real Wimp. */
static int check_screen(int left){
    int w=mode_w/2, x=left?0:w, home=left?w:0;
    int ok=secondary_left==left && primary_width==w;
    int screen_icon[10]={settings,ARROW_BASE+option_index(18)};
    must(_swix(Wimp_GetIconState,_IN(1),screen_icon));
    if((screen_icon[6]&SHADED) || !choice_enabled(18))return 1;
    select_value(option_index(18),1);
    if(screen_target!=SCREEN_PRIMARY)return 1;
    if(!ok){printf("ScreenExt layout %d %d %d\n",mode_w,primary_width,secondary_left);return 1;}
    if(!read_host(&return_x,&return_y))return 1;
    out_w=320;out_h=256;
    uint32_t *p=frame_resize(out_w,out_h);
    for(int i=0;i<320*256;i++)p[i]=0x00446440;
    scaled=0;screen_target=SCREEN_SECONDARY;
    live=1;viewer(0);
    int a[9]={display};
    must(_swix(Wimp_GetWindowState,_IN(1),a));
    int window=a[1]>=home && a[3]<=home+w;
    int locked=bind_capture();
    toggle_fullscreen();
    int f[9]={full};
    must(_swix(Wimp_GetWindowState,_IN(1),f));
    View v;
    int placed=active==full && f[1]==x && !f[2] && f[3]==x+w && f[4]==mode_h &&
               image_view(f,&v) && v.x>=x && v.x+v.width<=x+w;
    locked=locked && captured && cage.x0>=x && cage.x1<x+w;
    int event,block[64];
    for(int i=0;i<32;i++){
        must(_swix(Wimp_Poll,_INR(0,1)|_OUT(0),0,block,&event));
        if(event==1)paint(block,0);
        if(!event)break;
    }
    plots=0;
    int region[11]={full,0,-mode_h,w,0};
    paint(region,1);
    int released=release_shortcut(0x1ab) && !captured && !focused && active==full;
    focus();toggle_fullscreen();
    a[0]=display;
    must(_swix(Wimp_GetWindowState,_IN(1),a));
    window=window && active==display && a[1]>=home && a[3]<=home+w;
    unfocus();live=0;
    printf("ScreenExt left=%d placed=%d capture=%d release=%d window=%d plots=%u errors=%d\n",
           left,placed,locked,released,window,plots,plot_errors);
    return !(placed && locked && released && window && plots && !plot_errors);
}
static int check_capture(void) {
    static const int sizes[][2]={{320,256},{640,480},{1024,768},{1280,1024},{400,300}};
    int original=video_mb;
    printf("Choices VRAM=%d RAM=%d fit=%d\n",video_mb,mb,scaled);
    select_value(option_index(11),original==2);
    if(video_mb==original || strcmp(fields[11],original==2?"8 MB":"2 MB"))return 1;
    select_value(option_index(11),original==8);
    if(video_mb!=original)return 1;
    int original_x,original_y,ok=1,locked=0,escaped=0,unlocked=0;
    if(!read_host(&original_x,&original_y))return 1;
    return_x=original_x;return_y=original_y;
    int centred=1;
    active=display;
    for(unsigned i=0;i<sizeof sizes/sizeof sizes[0];i++){
        out_w=sizes[i][0];out_h=sizes[i][1];
        frame_resize(out_w,out_h);
        layout_view(i!=0);
        int state[9]={display};
        must(_swix(Wimp_GetWindowState,_IN(1),state));
        int visible_w=(state[3]-state[1])>>xe,visible_h=(state[4]-state[2])>>ye;
        View v;
        int native=image_view(state,&v) && (v.width>>xe)==width && (v.height>>ye)==height;
        if(!native || ((width<<xe)<=mode_w-64 && visible_w!=width) ||
           ((height<<ye)<=mode_h-112 && visible_h!=height))ok=0;
        int a[64],event;
        for(unsigned n=0;n<16;n++){
            must(_swix(Wimp_Poll,_INR(0,1)|_OUT(0),0,a,&event));
            if(event==1)paint(a,0);
            if(!event)break;
        }
        if(!i)locked=bind_capture();
        int x,y;
        move_host(0,0);
        if(!captured || !read_host(&x,&y) || x<cage.x0 || x>cage.x1 ||
           y<cage.y0 || y>cage.y1)escaped=1;
        for(int n=0;n<4;n++){
             if(!move_host(n&1?cage.x0+6:cage.x1-6,(cage.y0+cage.y1)/2))centred=0;
             sample_capture();
             if(!captured || !read_host(&x,&y) || near_edge(cage,x,y))centred=0;
         }
         printf("Guest=%dx%d visible=%dx%d native=%d bound=%d\n",width,height,
               visible_w,visible_h,native,captured && !escaped);
    }
    live=1;
     int prior=scaled;
     scaled=0;
     toggle_fullscreen();
     int wide[9]={full};
     must(_swix(Wimp_GetWindowState,_IN(1),wide));
     int entered=active==full && focused && captured && (wide[8]&(1<<16)) &&
                 wide[3]-wide[1]==mode_w && wide[4]-wide[2]==mode_h;
     toggle_fullscreen();
     int restored=active==display && focused && captured;
     scaled=1;
     toggle_fullscreen();toggle_fullscreen();
     int returned_fit=active==fit_display && focused && captured;
     scaled=0;viewer(0);
     if(!bind_capture())ok=0;
     scaled=prior;
     printf("Fullscreen entered=%d restored=%d fit=%d\n",entered,restored,returned_fit);
     if(!entered || !restored || !returned_fit)ok=0;
     int hotkey=release_shortcut(0x1ab) && !captured;
     live=0;
     drop_capture();
     int x,y;
     unlocked=move_host(0,0) && read_host(&x,&y) && x<4 && y<4;
    move_host(original_x,original_y);
    close_win(display);
     active=fit_display;
     layout_view(0);
     int state[9]={fit_display};
     must(_swix(Wimp_GetWindowState,_IN(1),state));
     View fitted;
     out_w=1024;out_h=768;frame_resize(out_w,out_h);
     int fit_ok=image_view(state,&fitted) && (fitted.width>>xe)<width &&
                fitted.width<=state[3]-state[1] && fitted.height<=state[4]-state[2];
     printf("Capture recentre=%d hotkey=%d fit=%d\n",centred,hotkey,fit_ok);
     if(!centred || !hotkey || !fit_ok)ok=0;
     printf("Capture resize=%d lock=%d escaped=%d release=%d errors=%d\n",
           ok,locked,escaped,unlocked,plot_errors);
    return !(ok && locked && !escaped && unlocked && !plot_errors);
}
/* Run only in a fresh, disposable lab application with the test ROM.
 * Exercise the same New, Save and selection handlers as Wimp clicks. */
static int check_profiles(void) {
    unsigned char c[256]={0};
    int add[]={0,0,4,settings,14};
    int save[]={0,0,4,settings,8};
    int toggle[]={0,0,4,settings,write_box},common[]={0,0,4,settings,shared_box};
    int tick[10]={settings,write_box};
    int parallel[]={0,0,4,settings,multicore_box};
    int parallel_icon[10]={settings,multicore_box};
    int vectors[]={0,0,4,settings,neon_box};
    int neon_icon[10]={settings,neon_box};
#define MTEST(condition) do { if(!(condition)){printf("Machine failure line %d\n",__LINE__);return 1;} } while(0)
    checking=1;
    MTEST(profile_type(MACHINES)==0 && profile_type(APP "LastVM")==0);
    MTEST(valid(APP "TestROM",1));
    action(1);
    int orig_mb=mb,orig_hz=hz,orig_mouse=mouse;
    MTEST(!multicore);
    for(int j=0;j<NOPTIONS;j++){
        int icon[10]={settings,options[j].field};
        int arrow[10]={settings,ARROW_BASE+j};
        must(_swix(Wimp_GetIconState,_IN(1),icon));
        must(_swix(Wimp_GetIconState,_IN(1),arrow));
        int right=options[j].field==5 || options[j].field==10 || options[j].field==16 ||
                  options[j].field==18 || options[j].field==20;
        MTEST(icon[2]==(right?704:196) && icon[4]==(right?1028:444));
        MTEST(arrow[2]==icon[4]+8 && arrow[4]==icon[4]+52);
    }
    puts("PASS aligned Choices fields and arrows");
    click(parallel);must(_swix(Wimp_GetIconState,_IN(1),parallel_icon));
    MTEST(multicore && (parallel_icon[6]&(1<<21)) && !(parallel_icon[6]&SHADED));
    int save_icon[10]={settings,8};
    must(_swix(Wimp_GetIconState,_IN(1),neon_icon));
    must(_swix(Wimp_GetIconState,_IN(1),save_icon));
    MTEST(neon_icon[3]==parallel_icon[3] && neon_icon[5]==parallel_icon[5]);
    MTEST(neon_icon[4]<parallel_icon[2] && neon_icon[3]>save_icon[5]);
    MTEST(!neon_choice && vidc_neon_available());
    click(vectors);
    must(_swix(Wimp_GetIconState,_IN(1),neon_icon));
    MTEST(neon_choice && (neon_icon[6]&(1<<21)) && !(neon_icon[6]&SHADED));
    cancel_choices();MTEST(!neon_choice && !multicore);
    action(1);
    int disabled[10]={settings,ARROW_BASE+option_index(18)};
    must(_swix(Wimp_GetIconState,_IN(1),disabled));
    MTEST((disabled[6]&SHADED) && !choice_enabled(18));
    popup(18);MTEST(!picking);
    for(int j=0;j<NOPTIONS;j++){
        const Choice *o=options+j;
        if(!choice_enabled(o->field))continue;
        int e[]={0,0,4,settings,ARROW_BASE+j};
        click(e);MTEST(picking==j+1);
        int ticks=0;
        for(int k=0;k<(o->value?o->count:machine_count+1);k++)ticks+=machine_menu[7+6*k]&1;
        MTEST(ticks==1);
        _swix(Wimp_CreateMenu,_IN(1),-1);
        menu_selection(o->count?o->count-1:0);
        if(o->value)MTEST(*o->value==o->values[o->count-1]);
    }
    int name[10]={settings,13},caption[10]={settings,name_caption};
    must(_swix(Wimp_GetIconState,_IN(1),name));
    must(_swix(Wimp_GetIconState,_IN(1),caption));
    MTEST((name[6]&SHADED) && (caption[6]&SHADED));
    popup(12);_swix(Wimp_CreateMenu,_IN(1),-1);menu_selection(machine_count);
    MTEST(creating && !allow_write && !image_readonly && !*new_name && !*rom_field);
    must(_swix(Wimp_GetIconState,_IN(1),name));
    must(_swix(Wimp_GetIconState,_IN(1),caption));
    MTEST(!(name[6]&SHADED) && !(caption[6]&SHADED));
    click(toggle);
    pick_machine(0);
    MTEST(!creating && !write_touched && profile_type(MACHINES)==0);
    int original_flag=profile_type(profile.allow);
    click(toggle);
    must(_swix(Wimp_GetIconState,_IN(1),tick));
    MTEST(allow_write==(original_flag!=1) && !!(tick[6]&(1<<21))==allow_write);
    strcpy(rom_field,"test");strcpy(disc,"image");
    int cancel[]={0,0,4,settings,9};click(cancel);
    MTEST(!write_touched && allow_write==(original_flag==1) && profile_type(profile.allow)==original_flag);
    MTEST(!choices_open && !quit && mb==orig_mb && hz==orig_hz && orig_mouse==mouse);
    MTEST(!strcmp(rom_field,"TestROM") && !*disc);
    action(1);
    for(int i=0;i<2;i++){
        popup(12);_swix(Wimp_CreateMenu,_IN(1),-1);menu_selection(machine_count);
        MTEST(creating && !allow_write);
        strcpy(new_name,i?"Select":"Classic");
        click(add);
        MTEST(!strcmp(profile.name,i?"Select":"Classic") && profile_type(profile.share)==2);
        MTEST(share_start() && !share_writable);
        Catalogue entry;
        MTEST(!share_info(PRIVATE_DISC,"Private",&entry) && entry.type==0);
        if(!i){
            MTEST(profile_write(MACHINES SEP "Classic" SEP "HostFS" SEP "Private","one",3));
            MTEST(!allow_write && profile_type(profile.allow)==0);
            click(toggle);MTEST(allow_write && profile_type(profile.allow)==0);
            click(save);MTEST(profile_type(profile.allow)==1 && !write_touched);
            click(toggle);click(cancel);
            MTEST(allow_write && profile_type(profile.allow)==1);
            action(1);click(toggle);click(save);
            MTEST(!allow_write && profile_type(profile.allow)==0 && share_start() && !share_writable);
            MTEST(profile_write(profile.allow,"yes",3));
            load_picker();MTEST(allow_write);
            click(toggle);click(save);
            MTEST(!allow_write && profile_type(profile.allow)==0 &&
                  profile_type(MACHINES SEP "Classic" SEP "WriteOff")==1);
            click(toggle);click(save);
            MTEST(share_start() && share_writable);
            MTEST(!share_info(PRIVATE_DISC,"Private",&entry) && entry.type==1 && entry.size==3);
        }
        MTEST(!strcmp(rom_field,profile.rom) && !*disc && video_mb==2);
        if(i)strcpy(rom_field,APP "TestROM");
        MTEST(!nat_enabled && screen_target==SCREEN_SECONDARY);
        select_value(option_index(18),1);
        MTEST(screen_target==(choice_enabled(18)?SCREEN_PRIMARY:SCREEN_SECONDARY));
        screen_target=SCREEN_PRIMARY;click(save);load_choices();
        MTEST(screen_target==SCREEN_PRIMARY);
        screen_target=SCREEN_SECONDARY;
        if(i){
            select_value(option_index(16),1);MTEST(nat_enabled==1);
            select_value(option_index(16),2);MTEST(nat_enabled==2);
            strcpy(peer_field,"192.168.1.20");
            click(save);load_choices();
            MTEST(nat_enabled==2 && !strcmp(peer_field,"192.168.1.20"));
            select_value(option_index(16),0);MTEST(!nat_enabled);
            peer_field[0]=0;
            select_value(option_index(16),1); /* Keep this disposable Wimp test offline. */
        }
        mb=128;
        popup(3);_swix(Wimp_CreateMenu,_IN(1),-1);menu_selection(4);
        MTEST(mb==256 && !strcmp(fields[3],"256 MB"));
        if(!i){select_value(option_index(3),0);MTEST(mb==16);}
        video_mb=i?8:2;
        click(save);
        MTEST(profile_type(profile.choices)==1 && profile_lock());
        MTEST(!profile_select("Default") && profile_load(c)==0);
        memset(c,0,256);c[0x80]=70+i;
        MTEST(profile_store(c));
        c[0x80]+=10;
        MTEST(profile_store(c));
        profile_unlock();
        printf("Created %s %s\n",profile.name,profile.share);
    }
    restore_choice();
    MTEST(!strcmp(profile.name,"Select") && video_mb==8 && mb==256 && !strcmp(rom_field,APP "TestROM"));
    popup(12);
    MTEST(machine_count==3);
    _swix(Wimp_CreateMenu,_IN(1),-1);
    for(int i=1;i<=2;i++){
        pick_machine(i);
        MTEST(!strcmp(profile.name,i==1?"Classic":"Select"));
        MTEST(nat_enabled==(i==2));
        MTEST(mb==(i==1?16:256) && video_mb==(i==1?2:8));
        MTEST(!strcmp(rom_field,i==1?profile.rom:APP "TestROM"));
        MTEST(allow_write==(i==1) && share_start() && share_writable==(i==1));
        MTEST(profile_lock() && profile_load(c)==1 && c[0x80]==79+i);
        cmos_init();cmos_reset();savecmos();
        MTEST(!cmos_failed && profile_load(c)==1 && c[0x80]==79+i);
        profile_unlock();
    }
    pick_machine(0);
    MTEST(!strcmp(profile.name,"Default") && !strcmp(profile.share,APP "HostFS"));
    pick_machine(2);
    popup(12);_swix(Wimp_CreateMenu,_IN(1),-1);menu_selection(machine_count);
    click(toggle);
    strcpy(new_name,"Writable");
    click(add);
    MTEST(!strcmp(profile.name,"Writable") && allow_write && profile_type(profile.allow)==1);
    MTEST(share_start() && share_writable);
    popup(12);_swix(Wimp_CreateMenu,_IN(1),-1);menu_selection(machine_count);
    MTEST(creating && !allow_write);
    MTEST(allow_shared && !shared_touched);
    int common_tick[10]={settings,shared_box};
    must(_swix(Wimp_GetIconState,_IN(1),common_tick));
    MTEST((common_tick[6]&(1<<21)) && !(common_tick[6]&SHADED));
    click(common); MTEST(!allow_shared && shared_touched && !allow_write);
    strcpy(new_name,"DraftSave");
    int protect[]={0,0,4,settings,protect_box};
    click(protect);MTEST(image_readonly && !allow_write);
    strcpy(rom_field,APP "TestROM");mb=64;turbo=2;
    MTEST(perf_mode==BALANCED && frame_skip==0);
    select_value(option_index(19),MAXIMUM);
    select_value(option_index(20),3);
    click(save);load_choices();
    MTEST(perf_mode==MAXIMUM && frame_skip==3);
    click(vectors);select_value(option_index(6),3);
    MTEST(neon_choice && turbo==3);
    click(parallel);MTEST(multicore);
    click(save);neon_choice=multicore=0;turbo=0;load_choices();
    MTEST(multicore);
    MTEST(neon_choice && turbo==3);
    select_value(option_index(6),2);
    MTEST(turbo==2 && image_readonly && !strcmp(profile.name,"DraftSave") && !creating && mb==64 && !strcmp(rom_field,APP "TestROM"));
    MTEST(profile_type(profile.allow)==0 && share_start() && !share_writable);
    MTEST(shared_online && !shared_icon && !allow_shared && !shared_writable && profile_type(profile.shared_ro)==1);
    click(common);click(save);load_choices();
    MTEST(allow_shared && profile_type(profile.shared_ro)==0 && share_start() && shared_icon && shared_writable);
    click(common);click(save);load_choices();
    MTEST(!allow_shared && profile_type(profile.shared_ro)==1 && share_start() && !shared_icon && !shared_writable);
    puts("PASS separate Shared write setting");
    pick_machine(2);
    MTEST(!strcmp(profile.name,"Select") && !allow_write && !image_readonly && profile_type(profile.allow)==0);
    MTEST(perf_mode==BALANCED && !frame_skip && !neon_choice && !multicore);
    click(vectors);MTEST(neon_choice);
    /* Keep Select as the most recently saved setup for the display tests. */
    click(save);
    click(toggle);
    strcpy(disc,rom_field);MTEST(!separate_media());
    strcpy(disc,MACHINES SEP "Select" SEP "Scratch");
    unsigned char blank[8192]={0};
    MTEST(profile_type(disc)==0 && profile_write(disc,blank,sizeof blank));
    MTEST(separate_media());
    boot();
    MTEST(live && vidc_using_neon());
    show_permission();click(parallel);must(_swix(Wimp_GetIconState,_IN(1),parallel_icon));
    MTEST(!multicore && (parallel_icon[6]&SHADED));
    puts("PASS Multicore default, click, cancel, save, isolation and live lock");
    writeide(0x1f6,0xe0);writeide(0x1f2,1);writeide(0x1f3,15);writeide(0x1f7,0x30);
    MTEST(readide(0x1f7)&8);
    for(unsigned n=0;n<256;n++)writeidew(0x5100+n);
    MTEST(!(readide(0x1f7)&9));
    resetide();
    writeide(0x1f6,0xe0);writeide(0x1f2,1);writeide(0x1f3,15);writeide(0x1f7,0x20);
    idecallback=0;callbackide();
    for(unsigned n=0;n<256;n++)MTEST(readidew()==0x5100+n);
    puts("ADFS image write and reset PASS");
    MTEST(share_writable && profile_type(profile.allow)==1);
    MTEST(allow_shared && shared_icon && shared_writable && profile_shared_writable());
    action(1);
    click(vectors);MTEST(!vidc_using_neon() && !neon_choice);
    cancel_choices();MTEST(vidc_using_neon() && neon_choice);
    action(1);click(vectors);click(save);cancel_choices();
    MTEST(!vidc_using_neon() && !neon_choice);
    puts("PASS NEON choice, isolation, Native trial, live switch and cancel");
    action(1);click(toggle);
    must(_swix(Wimp_GetIconState,_IN(1),tick));
    MTEST((tick[6]&SHADED) && allow_write && !write_touched);
    cancel_choices();
    click(common); MTEST(shared_writable && allow_shared && !shared_touched);
    MTEST(live && ram1 && config.mem_size==256 && config.vram_size==8 && hostfs_enabled);
    MTEST(config.network_type==NetworkType_NAT);
    mem_write32(0x1ffffffc,0x13572468);
    MTEST(mem_read32(0x1ffffffc)==0x13572468 && !mem_read32(0x1bfffffc));
    printf("Machine PASS choices CMOS HostFS Squash NAT RAM256\n");
#undef MTEST
    return 0;
}
#ifdef RPCEMU_SWITCH_TEST
#include "../tests/switch.h"
#endif
int main(int argc,char **argv){
    int messages[]={3,0x400c1,0},a[64],event;
    int benchbands=argc>1 && !strcmp(argv[1],"-benchbands");
    int fullplot=argc>1 && (!strcmp(argv[1],"-fullplot") || !strcmp(argv[1],"-benchfull"));
    use_bands=!fullplot;
    soak=argc>1 && !strcmp(argv[1],"-soak");
    if(soak)stop_at=SOAK_END;
    input_test=argc>1 && !strcmp(argv[1],"-inputtest");
    if(input_test)stop_at=INPUT_END;
    checking=argc>1 && !strcmp(argv[1],"-check");
    hold_frame=argc>1 && !strcmp(argv[1],"-capture");
    disc_test=argc>1 && !strcmp(argv[1],"-disctest");
    if(disc_test){stop_at=DISC_END;strcpy(disc,"<NRPX$Dir>.TestDisc");}
    host_test=argc>1 && !strcmp(argv[1],"-hosttest");
    if(host_test)stop_at=HOST_END;
    cpu_only=argc>1 && (!strcmp(argv[1],"-benchcpu") || !strcmp(argv[1],"-cpujit"));
    int bench_native=argc>1 && (!strcmp(argv[1],"-benchjit") || !strcmp(argv[1],"-cpujit"));
    combined=argc>1 && !strcmp(argv[1],"-benchboth");
    desktop_test=argc==3 && (!strcmp(argv[1],"-mwcboot") || !strcmp(argv[1],"-localboot"));
    /* Optional private test image, opened read-only by resetide. */
    if(argc==4 && !strcmp(argv[1],"-mwcboot")){
        if(strlen(argv[3])>=sizeof disc || !valid(argv[3],0))return 1;
        strcpy(disc,argv[3]);image_readonly=1;
        nat_enabled=1;neon_choice=1;desktop_test=2;
    }
    if(desktop_test){bench_native=1;stop_at=410000000u;}
    benchmarking=combined || cpu_only || bench_native || (argc>1 && !strcmp(argv[1],"-benchfull")) || host_test || disc_test || input_test || hold_frame || benchbands || soak || (argc>1 && !strcmp(argv[1],"-bench"));
    must(_swix(Wimp_Initialise,_INR(0,3)|_OUT(1),380,TASK,"RPCEmu 2",messages,&task));
    hostfs_skip=benchmarking && !host_test && !desktop_test;
    atexit(shutdown);
    read_mode();
    if(!benchmarking)restore_choice();
    if(argc>1 && !strcmp(argv[1],"-neon"))neon_choice=vidc_neon_available();
    bar=create_icon(-1,0,0,68,68,0x3002,"!rpcemu",0);
    make_settings();
    display=new_window(caption,sizeof caption,8192,8192,0);
    fit_display=new_window(caption,sizeof caption,8192,8192,3);
    full=new_window(caption,sizeof caption,8192,8192,2);
    if(argc>1 && !strcmp(argv[1],"-machinecheck"))return check_profiles();
    if(argc>1 && !strcmp(argv[1],"-screenleft"))return check_screen(1);
    if(argc>1 && !strcmp(argv[1],"-screenright"))return check_screen(0);
    if(argc>1 && !strcmp(argv[1],"-grabcheck"))return check_capture();
    if(checking) {
        /* Short native smoke test of a live update and both pointer calls. */
         uint32_t *pixels=frame_resize(64,64);
         for(unsigned i=0;i<64*64;i++)pixels[i]=0x00446440;
         out_w=out_h=64;
         show(display,256,256);
         for(unsigned i=0;i<24;i++){
             must(_swix(Wimp_Poll,_INR(0,1)|_OUT(0),0,a,&event));
             if(event==1)paint(a,0);
             if(!event)break;
         }
         plots=0;
         int block[11]={display,0,-256,256,0};
         paint(block,1);
         int hidden=host_pointer(1);
         int restored=host_pointer(0);
         printf("Update plots=%d errors=%d hide=%d restore=%d\n",plots,plot_errors,hidden,restored);
         if(!hidden || !restored || plot_errors)return 1;
         if(!check_pause()){puts("Pause/reopen failed");return 1;}
         puts("PASS automatic reopen and manual pause");
         printf("Wimp ready %dx%d bar=%d settings=%d display=%d full=%d\n",mode_w,mode_h,bar,settings,display,full);
        return 0;
    }
    if(cpu_only && argc>2 && !strcmp(argv[2],"quick"))stop_at=2000000;
    if(combined){if(!both_setup())return 1;}
    else if(benchmarking) {
        if(desktop_test){
            if(strlen(argv[2])>=sizeof rom_field)return 1;
            strcpy(rom_field,argv[2]);
            if(!strcmp(argv[1],"-mwcboot")){
                int tick[]={0,0,4,settings,multicore_box};click(tick);
                if(!multicore)return 1;
            }
        }
        native_enabled=bench_native;turbo=bench_native?3:1;mouse=0;boot();unfocus();
        if(!live)return 1;
        if(cpu_only)cpu_trial_init();
        benchmark_log("start");
    } else action(1);
#ifdef RPCEMU_SWITCH_TEST
    if(!switch_setup(argc,argv) || !switch_next())return 1;
#endif
    while(!quit){
        if(desktop_test==2 && worker_slices && executed<200000000u){
            /* Exercise Wimp menu handlers with the worker already parked. */
            action(3);
            if(!paused)return 1;
            action(3);action(4);
            if(paused)return 1;
            desktop_test=1;
            benchmark_log("pause-resume-reset");
        }
        if(desktop_test)desktop_input();
        unsigned entered=now();
        uint64_t limit=(turbo==1 || turbo==3)?UINT64_MAX:due_at(entered);
        if(desktop_test)limit=desktop_limit();
        if(live && !paused && engine_active() && executed<limit){
            config.cpu_idle=turbo==2;
            native_enabled=turbo==3;
            if(!engine_poll(a,&event,entered,limit)){
                worker_fault=1;paused=GUEST_PAUSED;
                engine_close();
                unfocus();
                report_error("The MWC worker stopped unexpectedly. The guest will close to protect its state.");
                return 1;
            }
        }else if(!live || paused || (turbo!=1 && turbo!=3 && executed>=due_at(entered)))
            must(_swix(Wimp_PollIdle,_INR(0,2)|_OUT(0),0,a,entered+((!live||paused)?15:1),&event));
        else must(_swix(Wimp_Poll,_INR(0,1)|_OUT(0),0,a,&event));
        returned_at=now();
        if(live && !paused)wait_cs+=returned_at-entered;
        if(live && !paused && returned_at-entered>maxoutside)maxoutside=returned_at-entered;
        unsigned event_key=0;
        switch(event){
        case 1: {
            paint(a,0);draw_calls++;
            unsigned cost=now()-returned_at;
            draw_total+=cost;if(cost>maxdraw)maxdraw=cost;
            break;
        }
        case 2:
             if(!live && (a[0]==display || a[0]==fit_display || a[0]==full))break;
             if(a[0]==full){
                 View v=monitor(screen_target);
                 a[1]=v.x;a[2]=0;a[3]=v.x+v.width;a[4]=v.height;a[5]=a[6]=0;
             }
             must(_swix(Wimp_OpenWindow,_IN(1),a));
             view_opened(a[0],0);
             if(a[0]==fit_display && (fit_w!=a[3]-a[1] || fit_h!=a[4]-a[2])){
                 fit_w=a[3]-a[1];fit_h=a[4]-a[2];
                 must(_swix(Wimp_ForceRedraw,_INR(0,4),a[0],0,-8192,8192,0));
             }
             if(captured && a[0]==active && !bind_capture())drop_capture();
             break;
        case 3:if(a[0]==settings)cancel_choices();else if(a[0]==active)action(CLOSE_VIEW_ACTION);
               else if(inspector.open && a[0]==inspector.window)inspect_close();
               else close_win(a[0]);
               break;
        case 4:break; /* A pointer leave is not a release shortcut. */
        case 6:click(a);break;
        case 8:
             if(a[0]==settings && a[6]==13 && creating && a[1]==13)new_machine();
             else if(a[0]==settings && a[6]==13)boot();
             else if(a[0]==settings && a[6]==27)cancel_choices();
             else if(a[0]!=active)_swix(Wimp_ProcessKey,_IN(0),a[6]);
             else if(focused && live && !paused && !benchmarking){
                 event_key=(unsigned)a[6];
             }
             break;
        case 9:menu_selection(a[0]);break;
        case 11:if(a[0]==active){drop_capture();focused=0;release_input();}break;
        case 12:if(a[0]==active)focused=1;break;
        case 17:case 18:message(a);break;
        }
        if(combined && quit){both_record("end status=FAIL reason=cancelled");break;}
        if(inspector.open && !quit)inspect_tick(now());
        service(event_key,event!=0);
#ifdef RPCEMU_SWITCH_TEST
        if(!switch_step())return 1;
#endif
        if(combined){
            if(plot_errors || executed>=stop_at || now()-phase_start>180000u)
                quit=!both_finish();
            continue;
        }
        if(benchmarking && !held_at && (plot_errors || executed>=stop_at || now()-start>(soak?1400000u:250000u))) {
            benchmark_log("end");
            if(desktop_test && frame && width==640 && height==480){
                FILE *fp=fopen(APP "Desktop","wb");
                if(fp){fwrite(frame->pixels,4,width*height,fp);fclose(fp);}
            }
            if(hold_frame && !plot_errors) {paused=GUEST_PAUSED;held_at=now();}
            else quit=1;
        }
        if(held_at && now()-held_at>180000)quit=1;
    }
    unfocus();
    return 0;
}
