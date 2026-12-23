/* SPDX-License-Identifier: GPL-2.0-or-later
 * Only the host picker selects a machine. The guest cannot supply any
 * component of a machine directory or override its write permission. */
#include "profile.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#endif
Profile profile={"Default",APP,APP "Choices",APP "ROM",APP "HostFS",APP "AllowWrite",APP "SharedRO",
                 APP "Modules" SEP,APP "Modules" SEP "Order",APP "CMOS",APP "MachLock"};
static int handle=-1;

int profile_name(const char *s) {
    return s && *s && strlen(s)<NAME_SIZE && strcasecmp(s,"Default") &&
        strspn(s,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==strlen(s);
}
int profile_type(const char *path) {
#ifdef __riscos__
    int type;
    _kernel_oserror *err=_swix(OS_File,_INR(0,1)|_OUT(0),17,path,&type);
    return err?((err->errnum&255)==0xd6?0:-1):type;
#else
    struct stat st;
    if(lstat(path,&st))return errno==ENOENT?0:-1;
    return S_ISDIR(st.st_mode)?2:S_ISREG(st.st_mode)&&st.st_nlink==1?1:-1;
#endif
}
static int make_dir(const char *path) {
#ifdef __riscos__
    return !_swix(OS_File,_INR(0,1)|_IN(4),8,path,0);
#else
    return !mkdir(path,0700);
#endif
}
/* An in-place update may lack Shared. Never replace an existing object. */
int profile_shared(void) {
    if(profile_type(SHARED_ROOT)==0)make_dir(SHARED_ROOT);
    return profile_type(SHARED_ROOT)==2;
}
/* Only a missing opt-out flag permits writes. A file, directory or
 * catalogue error is treated as read-only. Leave old AllowShare files alone. */
int profile_shared_writable(void) {
    return profile_type(profile.shared_ro)==0;
}
static int compare(const void *a,const void *b){return strcasecmp(a,b);}
int profile_list(char names[][NAME_SIZE]) {
    int n=1;
    strcpy(names[0],"Default");
    if(!profile_type(MACHINES))return n;
    if(profile_type(MACHINES)!=2)return -1;
#ifdef __riscos__
    int pos=0;
    while(pos!=-1){
        struct {unsigned load,exec,size,attrs,type; char leaf[260];} item;
        int count=0;
        memset(&item,0,sizeof item);
        if(_swix(OS_GBPB,_INR(0,6)|_OUTR(3,4),10,MACHINES,&item,1,pos,
                 sizeof item,0,&count,&pos))return -1;
        if(!count)break;
        if(item.type!=2 || !profile_name(item.leaf))continue;
        if(n>=MACHINE_LIMIT)return -1;
        strcpy(names[n++],item.leaf);
    }
#else
    DIR *dir=opendir(MACHINES);
    struct dirent *e;
    if(!dir)return -1;
    while((e=readdir(dir))){
        char path[80];
        if(!profile_name(e->d_name))continue;
        snprintf(path,sizeof path,MACHINES SEP "%.10s",e->d_name);
        if(profile_type(path)!=2)continue;
        if(n>=MACHINE_LIMIT){closedir(dir);return -1;}
        strcpy(names[n++],e->d_name);
    }
    closedir(dir);
#endif
    qsort(names+1,n-1,NAME_SIZE,compare);
    return n;
}
static void paths(Profile *p,const char *name) {
    strcpy(p->name,name);
    if(!strcmp(name,"Default"))strcpy(p->dir,APP);
    else snprintf(p->dir,sizeof p->dir,MACHINES SEP "%s" SEP,name);
    sprintf(p->choices,"%sChoices",p->dir);
    sprintf(p->rom,"%sROM",p->dir);
    sprintf(p->share,"%sHostFS",p->dir);
    sprintf(p->allow,"%sAllowWrite",p->dir);
    sprintf(p->shared_ro,"%sSharedRO",p->dir);
    sprintf(p->modules,"%sModules" SEP,p->dir);
    sprintf(p->order,"%sModules" SEP "Order",p->dir);
    sprintf(p->cmos,"%sCMOS",p->dir);
    sprintf(p->lock,"%sMachLock",p->dir);
}
int profile_create(const char *name) {
    char names[MACHINE_LIMIT][NAME_SIZE],path[80];
    if(handle!=-1 || !profile_name(name))return 0;
    int n=profile_list(names);
    if(n<1 || n>=MACHINE_LIMIT)return 0;
    for(int i=0;i<n;i++)if(!strcasecmp(names[i],name))return 0;
    if(!profile_type(MACHINES) && !make_dir(MACHINES))return 0;
    snprintf(path,sizeof path,MACHINES SEP "%s",name);
    if(profile_type(path)!=0 || !make_dir(path))return 0;
    Profile p;
    paths(&p,name);
    snprintf(path,sizeof path,"%sModules",p.dir);
    return make_dir(p.share) && make_dir(path) && profile_select(name);
}
int profile_select(const char *name) {
    if(handle!=-1 || !name)return 0;
    if(strcmp(name,"Default")){
        char path[80];
        if(!profile_name(name) || profile_type(MACHINES)!=2)return 0;
        snprintf(path,sizeof path,MACHINES SEP "%s",name);
        if(profile_type(path)!=2)return 0;
    }
    Profile p;
    memset(&p,0,sizeof p);
    paths(&p,name);
    profile=p;
    return 1;
}
/* Hold a file handle for the life of this guest. The file can stay
 * behind after a crash. Its existence alone never blocks a new start. */
int profile_lock(void) {
    if(handle!=-1)return 0;
    int type=profile_type(profile.lock);
    if(type!=0 && type!=1)return 0;
#ifdef __riscos__
    if(!type){
        FILE *f=fopen(profile.lock,"wb");
        if(!f || fclose(f))return 0;
    }
    int h=0;
    if(_swix(OS_Find,_INR(0,1)|_OUT(0),0xcf,profile.lock,&h) || !h)return 0;
    handle=h;
#else
    int h=open(profile.lock,O_CREAT|O_RDWR|O_NOFOLLOW,0600);
    if(h<0)return 0;
    if(flock(h,LOCK_EX|LOCK_NB)){close(h);return 0;}
    handle=h;
#endif
    return 1;
}
void profile_unlock(void) {
    if(handle==-1)return;
#ifdef __riscos__
    _swix(OS_Find,_INR(0,1),0,handle);
#else
    close(handle);
#endif
    handle=-1;
}
/* FileSwitch does not replace an existing destination on all filing
 * systems. Keep the last complete version until the new one is in place. */
int profile_write(const char *path,const void *data,size_t bytes) {
    char temp[96],backup[96];
    if(strlen(path)>80)return 0;
    sprintf(temp,"%sNew",path);sprintf(backup,"%sOld",path);
    int old=profile_type(path);
    if((old!=0 && old!=1) || profile_type(temp)!=0)return 0;
    FILE *f=fopen(temp,"wb");
    if(!f)return 0;
    int ok=fwrite(data,1,bytes,f)==bytes;
    if(fclose(f) || !ok){remove(temp);return 0;}
    if(old){
        if(profile_type(backup)!=0 || rename(path,backup)){remove(temp);return 0;}
    }
    if(rename(temp,path)){
        if(old)rename(backup,path);
        remove(temp);
        return 0;
    }
    if(old)remove(backup);
    return 1;
}
static unsigned char last[256];
static int loaded;
/* Return 1 for a complete image, 0 for first use, -1 for a damaged
 * or unreadable image. A failed load must never seed over saved state. */
int profile_load(unsigned char *bytes) {
    loaded=0;
    if(handle==-1)return 0;
    char old[96],temp[96];
    sprintf(old,"%sOld",profile.cmos);sprintf(temp,"%sNew",profile.cmos);
    int type=profile_type(profile.cmos);
    if(profile_type(old)!=0 || profile_type(temp)!=0)return -1;
    if(!type)return 0;
    if(type!=1)return -1;
    FILE *f=fopen(profile.cmos,"rb");
    if(!f)return -1;
    int ok=fread(last,1,256,f)==256 && fgetc(f)==EOF && !ferror(f);
    if(fclose(f) || !ok)return -1;
    memcpy(bytes,last,256);
    return loaded=1;
}
int profile_store(const unsigned char *bytes) {
    if(handle==-1)return 1; /* Probes and benchmarks are volatile. */
    if(loaded && !memcmp(bytes+16,last+16,240))return 1;
    if(!profile_write(profile.cmos,bytes,256))return 0;
    memcpy(last,bytes,256);
    loaded=1;
    return 1;
}
