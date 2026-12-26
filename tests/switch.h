/* Test-only Wimp driver. Build with make build/pi4/Switch,ff8. Supply two
 * read-only ROM filenames on the command line in a disposable app with
 * a SwitchTest marker and no Machines directory. Never run in a user app. */
#include "mem.h"
static FILE *switch_log;
static int turn,original_task;
static const char *test_names[]={"First","Second"};
#define EXPECT(test) do { if(!(test)){fprintf(switch_log,"FAIL line %d %s\n",__LINE__,#test);fflush(switch_log);return 0;} }while(0)
static int switch_setup(int argc,char **argv){
    if(argc!=3 || profile_type(APP "SwitchTest")!=1 || profile_type(MACHINES))return 0;
    switch_log=fopen(APP "SwitchLog","w");
    if(!switch_log)return 0;
    original_task=task;
    for(int i=0;i<2;i++){
        EXPECT(valid(argv[i+1],1) && profile_create(test_names[i]));
        char text[1024];
        int len=snprintf(text,sizeof text,"2 %d 30 0 3 0 %d %d 0 1 1 0 %d %d\n%s\n%s\n\nCD 0\n\n",
            i?16:64,i?2:8,!i,!i,!i,argv[i+1],i?"":APP "Scratch");
        EXPECT(len>0 && (size_t)len<sizeof text && profile_write(profile.choices,text,len));
    }
    EXPECT(profile_select("Default"));
    load_picker();
    return 1;
}
static int switch_next(void){
    int i=turn%2;
    EXPECT(task==original_task && !live && choices_open && choice_enabled(12));
    popup(12);_swix(Wimp_CreateMenu,_IN(1),-1);
    EXPECT(machine_count==3 && !strcmp(machines[i+1],test_names[i]));
    menu_selection(i+1);
    EXPECT(!strcmp(profile.name,test_names[i]));
    EXPECT(mb==(i?16:64) && video_mb==(i?2:8) && multicore==!i);
    fprintf(switch_log,"Start %d %s\n",turn,profile.name);fflush(switch_log);
    int start_button[]={0,0,4,settings,7};
    click(start_button);
    EXPECT(live && !paused && !choice_enabled(12) && !executed);
    EXPECT(!profile_select("Default") && config.mem_size==mb && config.vram_size==video_mb);
    EXPECT(!!engine_active()==!i && !!vidc_using_neon()==!i);
    EXPECT((config.network_type==NetworkType_NAT)==!i);
    EXPECT(rom && ram00 && vram && !frame && !presented);
    EXPECT(ram00[0]==0 && vram[0]==0);
    unfocus();
    return 1;
}
static int switch_step(void){
    if(executed<(turn<2?1250000000u:50000000u))return 1;
    fprintf(switch_log,"Running %s slots=%llu core=%u frame=%dx%d plots=%d errors=%d\n",
        profile.name,(unsigned long long)executed,worker_core,width,height,plots,plot_errors);
    fflush(switch_log);
    EXPECT(!plot_errors && !worker_fault);
    if(turn<2)EXPECT(frame && width && height && plots);
    if(turn==0){menu_selection(3);EXPECT(inspector.open);}
    if(turn==1)menu_selection(6);
    if(turn==2)action(CLOSE_VIEW_ACTION);
    if(turn==3)action(6);
    if(turn==4)action(1);
    int before=paused;
    switch_answer=2;menu_selection(8);
    EXPECT(live && paused==before && !choice_enabled(12));
    ram00[0]=vram[0]=0xdefaced;
    switch_answer=1;menu_selection(8);
    EXPECT(!live && !active && !engine_active() && !inspector.open);
    EXPECT(!frame && !presented && !rom && !ram00 && !vram && !executed);
    EXPECT(!hostfs_registered && !net_registered && !image_path);
    EXPECT(!captured && choices_open && !paused && task==original_task);
    EXPECT(profile_type(profile.cmos)==1 && profile_lock());
    profile_unlock();
    if(++turn<6)return switch_next();
    fprintf(switch_log,"PASS six sessions in task %d\n",task);
    fclose(switch_log);quit=1;return 1;
}
#undef EXPECT
