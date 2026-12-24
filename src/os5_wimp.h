/* SPDX-License-Identifier: GPL-2.0-or-later
 * The installer has its own small event loop. The guest has not started,
 * and machine selection cannot change while we are fetching files. */
#include "os5.h"
static struct {
    int win,dev,drive,install,cancel,description,status,check;
    int development,harddisc,stop,complete,heading,details;
    unsigned tick;
    char target[64],warning[128],line[84],note[84],action[12];
} wizard;

static void wizard_state(int id,int bits,int mask){
    int a[4]={wizard.win,id,bits,mask};
    _swix(Wimp_SetIconState,_IN(1),a);
}
static void wizard_update(int busy){
    int sel=1<<21;
    wizard_state(wizard.dev,(wizard.development?sel:0)|(busy?SHADED:0),sel|SHADED);
    wizard_state(wizard.drive,(wizard.harddisc?sel:0)|(busy?SHADED:0),sel|SHADED);
    wizard_state(wizard.install,busy?SHADED:0,SHADED);
    wizard_state(wizard.check,busy?SHADED:0,SHADED);
    strcpy(wizard.warning,wizard.harddisc?"Replace HostFS. Old files move to a backup.":"Keep the existing HostFS drive unchanged.");
    wizard_state(wizard.description,0,0);
    if(!busy){
        strcpy(wizard.line,wizard.development?"Development build from RISC OS Open":"Stable release from RISC OS Open");
        wizard_state(wizard.status,0,0);
    }
}
/* Completion is a terminal state in this window. Keep the indirect icon
 * strings alive until the next open. Never re-enter commit on a second click. */
static void wizard_finish(const Install5 *job,int access_ok,int last_ok){
    const char *leaf=strrchr(job->backup,SEP[0]);
    wizard.complete=1;
    snprintf(wizard.target,sizeof wizard.target,"Machine   %s",profile.name);
    snprintf(wizard.warning,sizeof wizard.warning,"Previous files saved in %s.",leaf?leaf+1:job->backup);
    strcpy(wizard.note,!access_ok?"Check drive permissions in Choices.":
                       !last_ok?"Could not save the last machine selection.":
                       job->disc?"ROM and HardDisc4 installed on this machine.":"ROM installed. HostFS is unchanged.");
    snprintf(wizard.line,sizeof wizard.line,"100%%   RISC OS %s installed",job->version);
    strcpy(wizard.action,"Done");
    wizard_state(wizard.heading,0,0);
    wizard_state(wizard.description,0,0);
    wizard_state(wizard.details,0,0);
    wizard_state(wizard.status,0,0);
    wizard_state(wizard.cancel,SHADED,SHADED);
    wizard_state(wizard.install,0,SHADED);
}
static int wizard_event(int busy){
    int a[64]={0},event;
    if(_swix(Wimp_Poll,_INR(0,1)|_OUT(0),busy?0:1,a,&event)){wizard.stop=1;return 0;}
    switch(event){
    case 0:return 0;
    case 1:paint(a,0);break;
    case 2:_swix(Wimp_OpenWindow,_IN(1),a);break;
    case 3:if(a[0]==wizard.win || a[0]==settings)wizard.stop=1;else close_win(a[0]);break;
    case 6:
        if(a[3]!=wizard.win || (a[2]!=1 && a[2]!=4))break;
        if(wizard.complete){
            if(a[4]==wizard.install && a[2]==4)wizard.stop=1;
            break;
        }
        if(a[4]==wizard.cancel)wizard.stop=1;
        if(busy)break;
        if(a[4]==wizard.install && a[2]==4)return 2;
        if(a[4]==wizard.check && a[2]==4)return 3;
        if(a[4]==wizard.drive)wizard.harddisc=!wizard.harddisc;
        if(a[4]==wizard.dev)wizard.development=!wizard.development;
        wizard_update(0);break;
    case 8:if(a[6]==27 || (wizard.complete && a[6]==13))wizard.stop=1;break;
    case 17:case 18:
        if(!a[4])quit=wizard.stop=1;
        if(a[4]==0x400c1)read_mode();
        break;
    }
    return 1;
}
static int wizard_progress(const char *phase,unsigned done,unsigned total){
    unsigned stamp=now();
    if(stamp-wizard.tick<4 && (!phase || done))return !wizard.stop;
    wizard.tick=stamp;
    if(phase){
        if(total)snprintf(wizard.line,sizeof wizard.line,"%s   %u%%",phase,done*100/total);
        else if(done)snprintf(wizard.line,sizeof wizard.line,"%s   %u KB",phase,done/1024);
        else snprintf(wizard.line,sizeof wizard.line,"%s...",phase);
        wizard_state(wizard.status,0,0);
    }
    for(int i=0;i<8 && !wizard.stop && wizard_event(1);i++){}
    return !wizard.stop;
}
static int empty_drive5(void){
    int type=profile_type(profile.share);
    if(!type)return 1;
    char leaf[256];
    int count=0;
    return type==2 && !_swix(OS_GBPB,_INR(0,6)|_OUT(3),9,profile.share,leaf,1,0,sizeof leaf,0,&count) && !count;
}
static void wizard_open(void){
    static char title[]="Install RISC OS 5";
    if(live)return;
    trim(new_name);
    if(creating && !profile_name(new_name)){
        report_error("Enter the new machine name first.");return;
    }
    snprintf(wizard.target,sizeof wizard.target,"Machine   %s%s",creating?new_name:profile.name,creating?" (new)":"");
    wizard.complete=0;
    strcpy(wizard.action,"Install");
    strcpy(wizard.note,"RPCEmu backs up the old ROM and Choices.");
    if(!wizard.win){
        int w=wizard.win=new_window(title,sizeof title,944,464,1);
        wizard.heading=control(w,28,-68,916,-16,0x17000035,wizard.target,sizeof wizard.target,"R2");
        wizard.dev=control(w,28,-132,916,-80,0x17003013,"Use development ROM instead of stable",0,"Soptoff,opton");
        wizard.drive=control(w,28,-190,916,-138,0x17003013,"Install HardDisc4 on this machine's HostFS",0,"Soptoff,opton");
        wizard.description=control(w,28,-248,916,-196,0x17000011,wizard.warning,sizeof wizard.warning,NULL);
        wizard.details=control(w,28,-298,916,-246,0x17000011,wizard.note,sizeof wizard.note,NULL);
        wizard.status=control(w,28,-362,916,-310,0x17000035,wizard.line,sizeof wizard.line,"R2");
        wizard.check=control(w,28,-436,310,-384,0x1700303d,"Check HTTPS",0,"R5,3");
        wizard.cancel=control(w,486,-436,680,-384,0x1700303d,"Cancel",0,"R5,3");
        wizard.install=control(w,704,-436,916,-384,0x1700303d,wizard.action,sizeof wizard.action,"R5,3");
    }
    wizard.development=wizard.stop=0;
    wizard_state(wizard.cancel,0,SHADED);
    wizard.harddisc=creating || empty_drive5();
    wizard_update(0);
    show(wizard.win,944,464);
    _swix(Wimp_SetCaretPosition,_INR(0,5),wizard.win,-1,0,0,1<<25,0);
    while(!wizard.stop){
        int event=wizard_event(0);
        if(event==2)break;
        if(event!=3)continue;
        /* This probe can be used on an existing installation without
         * creating a machine, staging an update or changing any files. */
        wizard_update(1);
        Install5 check;
        memset(&check,0,sizeof check);
        check.progress=wizard_progress;
        size_t length=0;
        Byte5 *page=os5_get(&check,"/content/downloads/riscpc",256*1024,&length);
        wizard_update(0);
        if(page){
            free(page);
            strcpy(wizard.line,"HTTPS verified. Download page received.");
            wizard_state(wizard.status,0,0);
        }else if(!wizard.stop)report_error(check.error);
    }
    if(!wizard.stop && (!creating || new_machine())){
        wizard_update(1);
        trim(disc);trim(peer_field);
        char buf[3*MAXPATH+160];
        int n=format_choices(buf,sizeof buf,profile.rom);
        Install5 job;
        memset(&job,0,sizeof job);
        job.choices=buf;job.development=wizard.development;job.disc=wizard.harddisc;
        job.progress=wizard_progress;
        if(n<=0 || (size_t)n>=sizeof buf)report_error("The machine settings are too long.");
        else if(os5_install(&job)){
            strcpy(rom_field,profile.rom);
            int locked=profile_lock(),ok=locked && commit_permission();
            if(locked)profile_unlock();
            int last=profile_write(APP "LastVM",profile.name,strlen(profile.name));
            read_permission();refresh_picker();update_labels();remember_choices();
            wizard_finish(&job,ok,last);
            while(!wizard.stop)wizard_event(0);
        }else if(!wizard.stop)report_error(job.error);
    }
    close_win(wizard.win);
    if(!quit)_swix(Wimp_SetCaretPosition,_INR(0,5),settings,-1,0,0,1<<25,0);
}
