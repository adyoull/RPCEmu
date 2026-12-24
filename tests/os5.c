/* SPDX-License-Identifier: GPL-2.0-or-later
 * Host harness. Supply a directory with the two ROOL pages and four ZIPs.
 * Use an empty temporary working directory for each run. */
#include "os5.h"
#include "profile.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
static const char *fixtures;
static int cancel,deny;
int __real_rename(const char *,const char *);
int __wrap_rename(const char *a,const char *b){
    if(deny && !--deny){errno=EACCES;return -1;}
    return __real_rename(a,b);
}
#ifndef LIVE_HTTPS
Byte5 *os5_get(Install5 *j,const char *path,size_t limit,size_t *length){
    (void)j;
    char file[1024];
    const char *name=strrchr(path,'/')+1;
    snprintf(file,sizeof file,"%s/%s%s",fixtures,name,strchr(name,'.')?"":".html");
    FILE *f=fopen(file,"rb");
    if(!f){fprintf(stderr,"Missing %s\n",file);exit(2);}
    Byte5 *data=malloc(limit+1);
    assert(data);
    size_t n=fread(data,1,limit+1,f);
    assert(!ferror(f) && n<=limit && !fclose(f));
    data[n]=0;*length=n;
    return data;
}
#endif
static int progress(const char *phase,unsigned n,unsigned limit){
    (void)limit;
    return !cancel || strcmp(phase,"Installing HardDisc4") || n<20;
}
static void run(Install5 *j,int expect){
    int success=os5_install(j);
    fprintf(stderr,"%s %s %s\n",success?"Installed":"Declined",j->version,success?j->backup:j->error);
    assert(success==expect);
}
int main(int argc,char **argv){
    assert(argc==3);
    fixtures=argv[1];
    Install5 j={.progress=progress,.disc=1,.development=atoi(argv[2])==1,.choices="new choices\n"};
    assert(profile_create("Five"));
    if(atoi(argv[2])==3){run(&j,1);return 0;}
    assert(profile_write(profile.rom,"old",3) && profile_write(profile.choices,"original",8));
    assert(profile_write(profile.cmos,"preserve",8) && profile_write("Machines/Five/HostFS/mine","old",3));
    if(atoi(argv[2])==2){run(&j,0);return 0;}
#ifndef LIVE_HTTPS
    assert(profile_lock());run(&j,0);profile_unlock();
    cancel=1;run(&j,0);cancel=0;
    assert(profile_type("Machines/Five/OS5Work00")==0 && profile_type("Machines/Five/HostFS/mine")==1);
    deny=6;run(&j,0);
    assert(profile_type("Machines/Five/OS5Save00")==0 && profile_type("Machines/Five/HostFS/mine")==1);
    j.disc=0;run(&j,1);assert(profile_type("Machines/Five/HostFS/mine")==1);
    assert(profile_type("Machines/Five/OS5Save00/ROM")==1);
    j.disc=1;
#endif
    run(&j,1);
    assert(profile_type("Machines/Five/HostFS/!Boot/!Run")==1);
    assert(!profile_type("Machines/Five/HostFS/HardDisc4") && !profile_type(profile.allow));
    return 0;
}
