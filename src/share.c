/* SPDX-License-Identifier: GPL-2.0-or-later
 * Only hostfs.c calls these functions with validated relative names.
 * No guest pointers or guest OS handles cross the native SWI boundary. */
#include "share.h"
#include "profile.h"
#include <string.h>
#include <stdio.h>
int share_writable,shared_writable,shared_online,shared_icon;
unsigned catalogue_calls;

#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
#define ROOT (disc==SHARED_DISC ? SHARED_ROOT : profile.share)
#define HOST(name,relative) char name[PATH_CAP+96]; \
    snprintf(name,sizeof name,"%s%s%s",ROOT,*(relative)?".":"",(relative))

static int status(_kernel_oserror *e)
{
    if(!e) return 0;
    switch(e->errnum&255){
        case 0xb4: case BUSY: case FULL: case PROTECTED: case MISSING:
            return e->errnum&255;
        default:return ACCESS;
    }
}
int share_start(void)
{
    share_writable=shared_writable=shared_online=shared_icon=0;
    if(profile_type(profile.share)!=2)return 0;
    share_writable=profile_type(profile.allow)==1;
    shared_online=profile_shared();
    shared_icon=shared_writable=shared_online && profile_shared_writable();
    return 1;
}
int share_info(ShareDisc disc,const char *path,Catalogue *c)
{
    HOST(p,path);
    memset(c,0,sizeof *c);
    int err=status(_swix(OS_File,_INR(0,1)|_OUT(0)|_OUTR(2,5),
        17,p,&c->type,&c->load,&c->exec,&c->size,&c->attrs));
    if(err==MISSING) {c->type=0;return 0;}
    if(!err)share_catalogue(c);
    return err;
}
/* OS_GBPB 10 returns packed, word-aligned names and catalogue
 * information together. Never invent offsets between returned records. */
int share_batch(ShareDisc disc,const char *path,int *offset,CatPage *page,unsigned want)
{
    HOST(p,path);
    if(!want || want>CAT_MAX)return ACCESS;
    int n=0;
    page->used=page->remaining=0;
    memset(page->data,0xff,sizeof page->data);
    ++catalogue_calls;
    int err=status(_swix(OS_GBPB,_INR(0,6)|_OUTR(3,4),
         10,p,page->data,want,*offset,sizeof page->data,0,&n,offset));
    if(err)return err;
    if((unsigned)n>want)return ACCESS;
    page->remaining=(unsigned)n;
    return 0;
}
int share_open(ShareDisc disc,const char *path,int mode,int *file)
{
    HOST(p,path);
    if(mode && !can_write(disc)) return PROTECTED;
    int err=status(_swix(OS_Find,_INR(0,1)|_OUT(0),mode==1?0x8f:mode?0xcf:0x4f,p,file));
    return err?err:*file?0:MISSING;
}
int share_close(int file)
{
    return status(_swix(OS_Find,_INR(0,1),0,file));
}
int share_io(ShareDisc disc,int file,unsigned pos,void *buf,unsigned size,int writing)
{
    unsigned left=0;
    if(writing && !can_write(disc)) return PROTECTED;
    int err=status(_swix(OS_GBPB,_INR(0,4)|_OUT(3),writing?1:3,file,buf,size,pos,&left));
    return err?err:left?(writing?FULL:ACCESS):0;
}
int share_extent(ShareDisc disc,int file,unsigned *size,int setting)
{
    if(setting && !can_write(disc)) return PROTECTED;
    if(setting) return status(_swix(OS_Args,_INR(0,2),3,file,*size));
    return status(_swix(OS_Args,_INR(0,1)|_OUT(2),2,file,size));
}
int share_change(ShareDisc disc,const char *path,unsigned reason,Catalogue *c)
{
    HOST(p,path);
    if(!can_write(disc) || !*path) return PROTECTED;
    if(reason!=1 && reason!=6 && reason!=8) return ACCESS;
    return status(_swix(OS_File,_INR(0,5),reason,p,c->load,c->exec,0,c->attrs&0x3b));
}
int share_rename(ShareDisc disc,const char *path,const char *dest)
{
    HOST(p,path);
    HOST(q,dest);
    if(!can_write(disc) || !*path || !*dest) return PROTECTED;
    return status(_swix(OS_FSControl,_INR(0,2),25,p,q));
}
int share_space(ShareDisc disc,uint64_t *avail,uint64_t *total)
{
    uint32_t a,t,ah,th;
    if(!_swix(OS_FSControl,_INR(0,1)|_OUT(0)|_OUT(1)|_OUT(3)|_OUT(4),
              55,ROOT,&a,&ah,&t,&th)){
        *avail=((uint64_t)ah<<32)|a;
        *total=((uint64_t)th<<32)|t;
        return 0;
    }
    /* Older host filing systems can still supply 32-bit values. */
    int err=status(_swix(OS_FSControl,_INR(0,1)|_OUT(0)|_OUT(2),49,ROOT,&a,&t));
    if(!err){*avail=a;*total=t;}
    return err;
}
#else
/* Linux regression fixture. Never enable writes. Resolve each component
 * beneath a pinned directory, refusing links, devices and special files. */
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>
#include <errno.h>
static int rootfd[2]={-1,-1};
static ShareDisc scan_disc;
static DIR *scan;
static int index_next;
static char scan_name[PATH_CAP];
/* The portable fixture uses the desktop HostFS spelling for literal
 * dots and spaces. Match the converted directory leaf, then open the
 * original dirent relative to the pinned directory, never a guest path. */
static int native_name(const char *host,char *leaf)
{
    size_t n=strlen(host);
    if(n>=LEAF_CAP || !strcmp(host,".") || !strcmp(host,".."))return 0;
    for(size_t i=0;i<n;i++)
        leaf[i]=host[i]=='.'?'/':host[i]==' '?(char)160:host[i];
    leaf[n]=0;
    return 1;
}
static int resolve(ShareDisc disc,const char *path)
{
    char copy[PATH_CAP];
    strcpy(copy,path);
    int fd=openat(rootfd[disc],".",O_RDONLY|O_DIRECTORY);
    for(char *p=copy;*p && fd>=0;){
        char *next=strchr(p,'.');
        if(next)*next++=0;
        DIR *dir=fdopendir(fd);
        if(!dir){close(fd);return -1;}
        struct dirent *de;
        int child=-1;
        errno=ENOENT;
        while((de=readdir(dir))){
            char leaf[LEAF_CAP];
            if(!native_name(de->d_name,leaf) || strcasecmp(leaf,p))continue;
            struct stat s;
            if(fstatat(fd,de->d_name,&s,AT_SYMLINK_NOFOLLOW)==0 &&
                (S_ISDIR(s.st_mode) || (S_ISREG(s.st_mode) && s.st_nlink==1)))
                child=openat(fd,de->d_name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
            break;
        }
        closedir(dir);
        fd=child;
        if(!next)break;
        p=next;
    }
    return fd;
}
int share_start(void)
{
    if(scan){closedir(scan);scan=NULL;}
    for(int i=0;i<2;i++)if(rootfd[i]>=0)close(rootfd[i]);
    rootfd[PRIVATE_DISC]=open(profile.share,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    rootfd[SHARED_DISC]=open(SHARED_ROOT,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    shared_online=rootfd[SHARED_DISC]>=0;
    /* The portable test backend is always read-only, even with both icons. */
    shared_icon=shared_online && profile_shared_writable();
    return rootfd[PRIVATE_DISC]>=0;
}
static void describe_entry(struct stat *s,Catalogue *c)
{
    memset(c,0,sizeof *c);
    if(S_ISDIR(s->st_mode)) c->type=2;
    else if(S_ISREG(s->st_mode) && s->st_nlink==1 && s->st_size<=0x7fffffff){
        c->type=1; c->size=s->st_size;
    }
    uint64_t stamp=((uint64_t)s->st_mtime+2208988800u)*100;
    c->load=0xffffff00u|((stamp>>32)&255);
    c->exec=(uint32_t)stamp;
    c->attrs=1;
}
int share_info(ShareDisc disc,const char *path,Catalogue *c)
{
    int fd=resolve(disc,path);
    struct stat s;
    memset(c,0,sizeof *c);
    if(fd<0)return 0;
    if(!fstat(fd,&s))describe_entry(&s,c);
    close(fd);
    return 0;
}
static int share_next(ShareDisc disc,const char *path,int *offset,char *name,Catalogue *c)
{
    *name=0;
    if(!scan || scan_disc!=disc || !*offset || index_next!=*offset || strcmp(scan_name,path)){
        if(scan)closedir(scan);
        scan=NULL;
        int fd=resolve(disc,path);
        if(fd<0)return MISSING;
        scan=fdopendir(fd);
        if(!scan){close(fd);return ACCESS;}
        scan_disc=disc;strcpy(scan_name,path);
        for(index_next=0;index_next<*offset;index_next++)
            if(!readdir(scan))break;
    }
    struct dirent *de=readdir(scan);
    if(!de){closedir(scan);scan=NULL;*offset=-1;return 0;}
    *offset=++index_next;
    struct stat s;
    if(native_name(de->d_name,name) &&
       !fstatat(dirfd(scan),de->d_name,&s,AT_SYMLINK_NOFOLLOW)){
        describe_entry(&s,c);
        if(!c->type)*name=0;
    }
    return 0;
}
int share_batch(ShareDisc disc,const char *path,int *offset,CatPage *page,unsigned want)
{
    if(!want || want>CAT_MAX)return ACCESS;
    unsigned pos=0;
    page->used=page->remaining=0;
    ++catalogue_calls;
    while(*offset!=-1 && page->remaining<want){
        char leaf[LEAF_CAP]={0};
        Catalogue c={0};
        int err=share_next(disc,path,offset,leaf,&c);
        if(err)return err;
        if(*offset==-1)break;
        char *at=(char *)page->data+pos;
        memcpy(at,&c,20);
        strcpy(at+20,leaf);
        pos+=(20+strlen(leaf)+4)&~3u;
        ++page->remaining;
    }
    return 0;
}
int share_open(ShareDisc disc,const char *path,int mode,int *file)
{
    if(mode)return PROTECTED;
    *file=resolve(disc,path);
    return *file<0?MISSING:0;
}
int share_close(int file){return close(file)?ACCESS:0;}
int share_io(ShareDisc disc,int file,unsigned pos,void *buf,unsigned size,int writing)
{
    if(writing)return PROTECTED;
    return pread(file,buf,size,pos)==(ssize_t)size?0:ACCESS;
}
int share_extent(ShareDisc disc,int file,unsigned *size,int setting)
{
    struct stat s;
    if(setting || fstat(file,&s))return ACCESS;
    *size=s.st_size;
    return 0;
}
int share_change(ShareDisc disc,const char *path,unsigned reason,Catalogue *c){return PROTECTED;}
int share_rename(ShareDisc disc,const char *path,const char *dest){return PROTECTED;}
int share_space(ShareDisc disc,uint64_t *avail,uint64_t *total){*avail=*total=0;return 0;}
#endif
