/* SPDX-License-Identifier: GPL-2.0-or-later
 * Install the Risc PC softload ROM and optionally the contents of HardDisc4.
 * Download links are deliberately restricted to ROOL's known filenames.
 * The Wimp front end supplies the selection and serialized Choices. */
#include "os5.h"
#include "profile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <zlib.h>
#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#define MB (1024u*1024u)
#define RPC_DIR "/zipfiles/platform/riscpc/"
#define HD_DIR "/zipfiles/platform/common/"
#define ROM_PATH "soft/!Boot/Resources/SoftLoad/riscos"
#define HD_ROOT "HardDisc4/"
#define U16(p) ((unsigned)(p)[0]|((unsigned)(p)[1]<<8))
#define U32(p) (U16(p)|(U16((p)+2)<<16))
typedef struct {
    Install5 *job;
    char work[96];
    char **created;
    unsigned used;
} Stage5;

static int fail(Install5 *job,const char *msg){
    if(!job->error[0])snprintf(job->error,sizeof job->error,"%s",msg);
    return 0;
}
static int available(const char *page,const char *file){
    const char *p=page;
    size_t len=strlen(file);
    while((p=strstr(p,file))){
        if(p>page && (p[-1]=='"' || p[-1]=='\'') && strchr("\"'?",p[len]) && p[len])return 1;
        p+=len;
    }
    return 0;
}
static int resolve(Install5 *j,char *rom,char *disc){
    size_t n;
    char *page=(char *)os5_get(j,"/content/downloads/riscpc",256*1024,&n);
    if(!page)return 0;
    int minor;
    for(minor=99;minor>=0;minor--){
        snprintf(j->version,sizeof j->version,"5.%02d",minor);
        snprintf(rom,128,RPC_DIR "%s.%s.zip",j->development?"IOMDHALDev":"IOMD-Soft",j->version);
        if(available(page,rom))break;
    }
    free(page);
    if(minor<0){j->version[0]=0;return fail(j,"No matching Risc PC softload ROM on the RISC OS Open download page.");}
    if(!j->disc)return 1;
    page=(char *)os5_get(j,"/content/downloads/common",256*1024,&n);
    if(!page)return 0;
    if(j->development)strcpy(disc,HD_DIR "HardDisc4.zip");
    else snprintf(disc,128,HD_DIR "HardDisc4.%s.zip",j->version);
    int ok=available(page,disc);
    free(page);
    return ok || fail(j,"RISC OS Open does not list a matching HardDisc4 download.");
}
static int make_dir5(const char *name){
    if(profile_type(name)!=0)return 0;
#ifdef __riscos__
    return !_swix(OS_File,_INR(0,1)|_IN(4),8,name,0);
#else
    return mkdir(name,0700)==0;
#endif
}
static void remove5(const char *name){
#ifdef __riscos__
    _swix(OS_File,_INR(0,1),6,name);
#else
    remove(name);
#endif
}
/* Only remove entries we actually made, in reverse creation order. */
static int add5(Stage5 *s,const char *path,const Byte5 *data,size_t n,const Byte5 *arc){
    if(s->used>=8196 || profile_type(path)!=0)return 0;
    char *owned=strdup(path);
    if(!owned)return 0;
    if(!data){
        if(!make_dir5(path)){free(owned);return 0;}
        s->created[s->used++]=owned;
        return 1;
    }
    FILE *f=fopen(path,"wb");
    if(!f){free(owned);return 0;}
    s->created[s->used++]=owned;
    int ok=fwrite(data,1,n,f)==n;
    if(fclose(f) || !ok)return 0;
#ifdef __riscos__
    /* Restore ARC0 load/exec (including type and date). Keep local owner
     * read access and omit lock bits so a failed stage can be removed. */
    if(arc && _swix(OS_File,_INR(0,5),1,path,U32(arc),U32(arc+4),0,(U32(arc+8)&0x33)|1))return 0;
#else
    (void)arc;
#endif
    return 1;
}
static int leaf5(char *dest,const Byte5 *name,size_t len){
    if(!len || len>220)return 0;
    size_t first=0;
    for(size_t i=0;i<=len;i++){
        if(i==len || name[i]=='/'){
            size_t n=i-first;
            if(!n || n>100 || (n==1 && name[first]=='.') ||
               (n==2 && !memcmp(name+first,"..",2)))return 0;
            dest[i]=i==len?0:SEP[0];
            first=i+1;
        }else{
            if(!name[i] || !strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!+-._~[]",name[i]))return 0;
            dest[i]=name[i];
#ifdef __riscos__
            if(name[i]=='.')dest[i]='/';
#endif
        }
    }
    return 1;
}
static const Byte5 *metadata5(const Byte5 *p,size_t n){
    while(n>=4){
        unsigned m=U16(p+2);
        if(m>n-4)return NULL;
        if(U16(p)==0x4341 && m==20 && !memcmp(p+4,"ARC0",4))return p+8;
        p+=4+m;n-=4+m;
    }
    return NULL;
}
static int rom5(const Byte5 *p,size_t n,const char *version){
    if((n!=4*MB && n!=8*MB) || U32(p)!=0xe59ff038)return 0;
    char marker[32];
    size_t k=snprintf(marker,sizeof marker,"RISC OS %s",version);
    for(size_t i=0;i+k<n;i++)if(p[i]=='R' && !memcmp(p+i,marker,k+1))return 1;
    return 0;
}
static int unpack5(Byte5 *out,unsigned size,const Byte5 *in,unsigned packed,unsigned method){
    if(!method && size==packed){memcpy(out,in,size);return 1;}
    if(method!=8)return 0;
    z_stream z;
    memset(&z,0,sizeof z);
    z.next_in=(Bytef *)in;z.avail_in=packed;z.next_out=out;z.avail_out=size+1;
    if(inflateInit2(&z,-MAX_WBITS)!=Z_OK)return 0;
    int ok=inflate(&z,Z_FINISH)==Z_STREAM_END && z.total_out==size && z.total_in==packed;
    inflateEnd(&z);
    return ok;
}
/* Bounded classic ZIP reader. Never use a ZIP filename as a destination
 * outside the new HostFS directory. No links, permissions or path aliases
 * are taken from the archive's platform-specific external attributes. */
static int extract5(Stage5 *s,const Byte5 *zip,size_t n,int disc){
    Install5 *j=s->job;
    if(n<22)return 0;
    size_t end=n-22;
    while(U32(zip+end)!=0x06054b50 || end+22+U16(zip+end+20)!=n){
        if(!end || n-end>=65557)return 0;
        end--;
    }
    const Byte5 *e=zip+end;
    unsigned entries=U16(e+10);
    size_t pos=U32(e+16),central=pos;
    if(U32(e+4) || U16(e+8)!=entries || entries>8192 || pos>end || U32(e+12)!=end-pos)return 0;
    char base[128],path[384];
    snprintf(base,sizeof base,"%s" SEP "%s",s->work,disc?"HostFS":"ROM");
    if(disc && !add5(s,base,NULL,0,NULL))return fail(j,"Cannot create the staged HostFS directory.");
    unsigned total=0,found=0;
    for(unsigned i=0;i<entries;i++){
        if(!j->progress(disc?"Installing HardDisc4":"Checking the ROM",i,entries))return fail(j,"Installation cancelled.");
        if(end-pos<46)return 0;
        const Byte5 *c=zip+pos,*name=c+46;
        unsigned fn=U16(c+28),ex=U16(c+30),len=46+fn+ex+U16(c+32);
        if(U32(c)!=0x02014b50 || len>end-pos || !fn || U16(c+34))return 0;
        pos+=len;
        int dir=name[fn-1]=='/';
        if(disc){
            size_t prefix=sizeof(HD_ROOT)-1;
            if(fn<=prefix || memcmp(name,HD_ROOT,prefix))continue;
            char tail[224];
            if(!leaf5(tail,name+prefix,fn-prefix-dir))return 0;
            snprintf(path,sizeof path,"%s" SEP "%s",base,tail);
        }else{
            if(fn!=sizeof(ROM_PATH)-1 || memcmp(name,ROM_PATH,fn))continue;
            strcpy(path,base);
        }
        unsigned size=U32(c+24),packed=U32(c+20),method=U16(c+10),flags=U16(c+8);
        size_t off=U32(c+42);
        if(flags&~0x806u || size>8*MB || (total+=size)>64*MB || off>central || central-off<30)return 0;
        const Byte5 *local=zip+off;
        unsigned head=30+fn+U16(local+28);
        if(U32(local)!=0x04034b50 || U16(local+26)!=fn || head>central-off ||
           memcmp(local+30,name,fn) || U16(local+6)!=flags || U16(local+8)!=method ||
           U32(local+14)!=U32(c+16) || U32(local+18)!=packed || U32(local+22)!=size ||
           packed>central-off-head)return 0;
        const Byte5 *arc=metadata5(name+fn,ex);
        if(!arc || (dir && (size || packed)))return 0;
        Byte5 *data=NULL;
        if(!dir){
            data=malloc(size+1);
            if(!data)return fail(j,"Insufficient memory to extract the download.");
            if(!unpack5(data,size,local+head,packed,method) ||
               crc32(0,data,size)!=U32(c+16) || (!disc && !rom5(data,size,j->version))){
                free(data);return 0;
            }
            if(!disc || (fn==sizeof(HD_ROOT "!Boot/!Run")-1 && !memcmp(name,HD_ROOT "!Boot/!Run",fn) && size))found++;
        }
        int ok=add5(s,path,data,size,arc);
        free(data);
        if(!ok)return fail(j,"Cannot store a file. Check free space, directory names and write access.");
    }
    return pos==end && found==1;
}
static int fetch5(Stage5 *s,const char *path,int disc){
    size_t n;
    Install5 *j=s->job;
    Byte5 *zip=os5_get(j,path,(disc?24:10)*MB,&n);
    if(!zip)return 0;
    int ok=extract5(s,zip,n,disc);
    free(zip);
    return ok || fail(j,disc?"Invalid HardDisc4 archive or missing !Boot.!Run.":"Invalid Risc PC ROM archive or unexpected ROM version.");
}
static int commit5(Stage5 *s){
    Install5 *j=s->job;
    const char *leaf[]={"ROM","Choices","HostFS"};
    const char *dest[]={profile.rom,profile.choices,profile.share};
    char src[3][128],old[3][128];
    int present[3],count=j->disc?3:2,moved=0,put=0,ok=1;
    for(int i=0;i<count;i++){
        snprintf(src[i],128,"%s" SEP "%s",s->work,leaf[i]);
        snprintf(old[i],128,"%s" SEP "%s",j->backup,leaf[i]);
        present[i]=profile_type(dest[i]);
        if(present[i] && present[i]!=(i==2?2:1))return fail(j,"Unexpected object at the ROM, Choices or HostFS location.");
    }
    if(!make_dir5(j->backup))return fail(j,"Cannot create a backup folder for this machine.");
    for(;moved<count;moved++)
        if(present[moved] && rename(dest[moved],old[moved]))goto recover;
    for(;put<count;put++)
        if(profile_type(dest[put]) || rename(src[put],dest[put]))goto recover;
    return 1;
recover:
    while(put>0){
        --put;
        if(rename(dest[put],src[put]))ok=0;
    }
    while(moved>0){
        --moved;
        if(present[moved] && (profile_type(dest[moved]) || rename(old[moved],dest[moved])))ok=0;
    }
    if(ok){remove5(j->backup);return fail(j,"Could not replace the files. The original machine was restored.");}
    snprintf(j->error,sizeof j->error,"Restore incomplete. Keep %s and %s for recovery.",j->backup,s->work);
    return -1;
}
int os5_install(Install5 *j){
    Stage5 s;
    char rom[128],disc[128],choices[128];
    int result=0;
    memset(&s,0,sizeof s);s.job=j;
    j->error[0]=j->backup[0]=j->version[0]=0;
    if(!j->choices || !*j->choices || !j->progress)return fail(j,"Missing machine settings.");
    if(!profile_lock())return fail(j,"Machine in use or folder not writable.");
    for(unsigned i=0;i<100;i++){
        snprintf(s.work,sizeof s.work,"%sOS5Work%02u",profile.dir,i);
        snprintf(j->backup,sizeof j->backup,"%sOS5Save%02u",profile.dir,i);
        if(!profile_type(s.work) && !profile_type(j->backup))break;
        s.work[0]=0;
    }
    if(!s.work[0]){fail(j,"No free OS5 backup name. Check the selected machine folder.");goto done;}
    if(!resolve(j,rom,disc))goto done;
    s.created=calloc(8196,sizeof *s.created);
    if(!s.created || !make_dir5(s.work)){fail(j,"Cannot stage downloads in the selected machine folder.");goto done;}
    snprintf(choices,sizeof choices,"%s" SEP "Choices",s.work);
    if(!add5(&s,choices,(const Byte5 *)j->choices,strlen(j->choices),NULL))
        fail(j,"Cannot stage new machine choices.");
    else if(fetch5(&s,rom,0) && (!j->disc || fetch5(&s,disc,1))){
        if(j->progress("Saving the machine",0,0))result=commit5(&s);
        else fail(j,"Installation cancelled.");
    }
    while(s.used){
        char *path=s.created[--s.used];
        if(!result)remove5(path);
        free(path);
    }
    if(result>=0)remove5(s.work);
done:
    profile_unlock();
    free(s.created);
    return result==1;
}
