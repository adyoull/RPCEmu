/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native port of RPCEmu HostFS protocol 3.
 * Original HostFS copyright (C) 2005-2010 Matthew Howkins.
 * Only the guest-side ABI is shared with the desktop path implementation. */
#include "hostfs.h"
#include "profile.h"
#include "share.h"
#include "arm.h"
#include "cp15.h"
#include "mem.h"
#include <strings.h>
#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
static unsigned io_now(void){return (unsigned)_swi(OS_ReadMonotonicTime,_RETURN(0));}
#elif defined(HOSTFS_TIMING_TEST)
#include <time.h>
static unsigned io_now(void){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (unsigned)t.tv_sec*100u+(unsigned)t.tv_nsec/10000000u;
}
#else
/* Keep synthetic host traces repeatable. */
static unsigned io_now(void){return 0;}
#endif

#define LIMIT (32u*1024u*1024u)
#define MAX_HANDLES 64
#define TRY(call) do {int result_=(call); if(result_) return result_;} while(0)
typedef struct { int used,file,update; ShareDisc disc; char path[PATH_CAP]; } Handle;
static Handle handles[MAX_HANDLES+1];
/* FileSwitch owns the stream buffer. Keep writes synchronous and use
 * the original 1 KiB contract for the last, zero-padded stream read. */
enum { STREAM_BUFFER=1024 };
static unsigned char block[131072];
int hostfs_enabled, hostfs_skip;
unsigned hostfs_last_op,hostfs_last_reason,hostfs_last_error,hostfs_epoch;
unsigned hostfs_pending_cs,hostfs_elapsed_cs;
unsigned hostfs_registered,hostfs_calls,hostfs_read,hostfs_written,hostfs_errors;

void hostfs_reset(void)
{
    for(unsigned i=1;i<=MAX_HANDLES;i++)
        if(handles[i].used) share_close(handles[i].file);
    memset(handles,0,sizeof handles);
    hostfs_pending_cs=0;
    hostfs_epoch++;hostfs_last_op=hostfs_last_reason=hostfs_last_error=0;
    hostfs_registered=hostfs_calls=hostfs_read=hostfs_written=hostfs_errors=0;
}
/* Disc label protocol adapted from David Ramsden's RPCEmu Extended
 * PR #291. Never use a label as a host path. HostFS remains an alias. */
static char disc_label[11]="HostFS";
static int valid_label(const char *p){
    return p && *p && strlen(p)<=10 && strcasecmp(p,"Shared") &&
        strspn(p,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==strlen(p);
}
static void label_path(char *p){
    sprintf(p,"%sDiscName",profile.dir);
}
static void load_label(void){
    char path[80],buf[12];
    strcpy(disc_label,"HostFS");
    label_path(path);
    if(profile_type(path)!=1)return;
    FILE *f=fopen(path,"rb");
    if(!f)return;
    size_t n=fread(buf,1,11,f);
    buf[n]=0;
    if(!ferror(f) && strlen(buf)==n && valid_label(buf))strcpy(disc_label,buf);
    fclose(f);
}
static int private_label(const char *s){
    return !strcasecmp(s,"HostFS") || !strcasecmp(s,disc_label);
}
void hostfs_init(void)
{
    load_label();
    hostfs_enabled=!hostfs_skip && share_start();
    if(hostfs_enabled){
        static int registered;
        if(!registered)registered=atexit(hostfs_reset)==0;
        rpclog("HostFS %s, Shared %s\n",share_writable?"read/write":"read only",
            shared_online?(shared_writable?"read/write":"read only"):"offline");
    }
}

/* Check the entire guest range before changing a file. Reject wrapping
 * addresses, unmapped pages and device registers. Read-only ROM is OK. */
static int valid(uint32_t a,uint32_t n,int output)
{
    if(!n)return 1;
    if(!a || n>LIMIT || n-1>UINT32_MAX-a)return 0;
    for(;;){
        uint32_t phys=mmu?translateaddress(a,output,0):a;
        phys&=0x1fffffff;
        if(arm.event&0x40)return 0;
        if(!mem_guest_ram(phys) && (output || phys>=ROMSIZE))
            return 0;
        unsigned step=4096-(a&4095);
        if(n<=step)return 1;
        a+=step;
        n-=step;
    }
}
static int send_bytes(uint32_t a,const unsigned char *buf,unsigned n)
{
    if(!valid(a,n,1))return ACCESS;
    for(unsigned i=0;i<n;i++)mem_write8(a+i,buf[i]);
    return 0;
}
static int string_at(uint32_t a,char *s,unsigned max)
{
    if(!a || a>UINT32_MAX-max)return ACCESS;
    for(unsigned i=0;i<max;i++){
        if((!i || !((a+i)&4095)) && !valid(a+i,1,0))return ACCESS;
        s[i]=mem_read8(a+i);
        if(!s[i])return 0;
    }
    return ACCESS;
}
static int disc_name_op(uint32_t *r){
    if(r[9]==8){
        unsigned len=strlen(disc_label),space=r[1];
        r[1]=len;
        if(!r[0] || !space)return 0;
        if(space<=len)return ACCESS;
        return send_bytes(r[0],(const unsigned char *)disc_label,len+1);
    }
    char label[11],path[80];
    if(!share_writable)return PROTECTED;
    /* Op 9 distinguishes a bad label from failure to save a valid one.
       The Filer and *HostFS_NameDisc share the same error mapping. */
    if(string_at(r[0],label,sizeof label) || !valid_label(label))return BAD_LABEL;
    if(!strcmp(label,disc_label))return 0;
    label_path(path);
    if(!profile_write(path,label,strlen(label)))return ACCESS;
    strcpy(disc_label,label);
    return 0;
}
int share_leaf(const char *name)
{
    /* Native names already use '/' for a full stop and 0xa0 for a
     * hard space. Preserve literal punctuation (notably Iconv's [Lat1])
     * and top-bit characters. Never forward host path syntax, wildcards,
     * system variables or command controls from guest-supplied paths. */
    size_t n=strlen(name);
    if(!n || n>=LEAF_CAP || !strcmp(name,"/") || !strcmp(name,"//"))return 0;
    for(const unsigned char *p=(const unsigned char *)name;*p;p++)
        if(*p<=32 || *p==127 || strchr(".$^@%&\\:*#<>|\"",*p))return 0;
    return 1;
}
static int pathname(uint32_t a,ShareDisc *disc,char *relative)
{
    char buf[PATH_CAP],*s=buf;
    TRY(string_at(a,buf,sizeof buf));
    *disc=PRIVATE_DISC;
    if(*s==':'){
        char *end=strchr(++s,'.');
        if(!end)return NO_DISC;
        *end=0;
        if(!strcasecmp(s,"Shared") && shared_online)*disc=SHARED_DISC;
        else if(!private_label(s))return NO_DISC;
        s=end+1;
    }
    if(*s++!='$')return ACCESS;
    if(!*s){*relative=0;return 0;}
    if(*s++!='.')return ACCESS;
    for(char *p=s;;){
        char *end=strchr(p,'.');
        if(end)*end=0;
        if(!share_leaf(p))return ACCESS;
        if(!end)break;
#ifdef __riscos__
        /* A host image such as a ZIP is a single guest file. Don't
         * delegate access to its descendants to the host image FS. */
        Catalogue parent;
        TRY(share_info(*disc,s,&parent));
        if(parent.type!=2)return MISSING;
#endif
        *end='.';
        p=end+1;
    }
    strcpy(relative,s);
    return 0;
}
static void info(ShareDisc disc,uint32_t *r,const Catalogue *c)
{
    r[2]=c->load;r[3]=c->exec;r[4]=c->size;
    r[5]=can_write(disc)?c->attrs:c->attrs&~0x22u;
}
/* The complete range was validated before entering this routine. Let
 * the normal first byte access install a map and mark dirty pages. Never
 * span a guest page or bypass a slow mapping, ROM protection or byte order. */
static void copy_block(uint32_t addr,unsigned char *buf,unsigned len,int from_guest)
{
    while(len){
        unsigned n=4096-(addr&4095);
        if(n>len)n=len;
        if(from_guest)*buf=mem_read8(addr);
        else mem_write8(addr,*buf);
#if defined(RPCEMU_NO_DEBUGGER) && !defined(_RPCEMU_BIG_ENDIAN)
        uintptr_t map=(from_guest?vraddrl:vwaddrl)[addr>>12];
        if(!(map&(from_guest?1u:3u))){
            unsigned char *ptr=(unsigned char *)(map+addr);
            if(from_guest)memcpy(buf+1,ptr+1,n-1);
            else memcpy(ptr+1,buf+1,n-1);
        }else
#endif
        for(unsigned i=1;i<n;i++){
            if(from_guest)buf[i]=mem_read8(addr+i);
            else mem_write8(addr+i,buf[i]);
        }
        addr+=n;buf+=n;len-=n;
    }
}
static int transfer(ShareDisc disc,int file,uint32_t pos,uint32_t addr,uint32_t size,int writing,int zeros)
{
    if(size>LIMIT || pos>0x7fffffffu-size || (!zeros && !valid(addr,size,!writing)))
        return ACCESS;
    if(zeros)memset(block,0,sizeof block);
    while(size){
        unsigned n=size<sizeof block?size:sizeof block;
        if(writing && !zeros)
            copy_block(addr,block,n,1);
        TRY(share_io(disc,file,pos,block,n,writing));
        if(!writing){
            copy_block(addr,block,n,0);
            hostfs_read+=n;
        }else hostfs_written+=n;
        pos+=n;addr+=n;size-=n;
    }
    return 0;
}
static int open_file(uint32_t *r)
{
    ShareDisc disc;
    char path[PATH_CAP];
    Catalogue c;
    unsigned mode=r[0],i;
    TRY(pathname(r[1],&disc,path));
    if(mode>2 || !*path)return ACCESS;
    if(mode && !can_write(disc))return PROTECTED;
    TRY(share_info(disc,path,&c));
    if(!c.type && mode!=1){r[1]=0;return 0;}
    if(c.type>1)return ACCESS;
    for(i=1;i<=MAX_HANDLES && handles[i].used;i++){}
    if(i>MAX_HANDLES)return BUSY;
    Handle *h=handles+i;
    TRY(share_open(disc,path,mode,&h->file));
    h->used=1;h->update=mode!=0;h->disc=disc;
    strcpy(h->path,path);
    r[0]=mode?0xc0000000u:0x40000000u;
    r[1]=i;r[2]=STREAM_BUFFER;r[3]=mode==1?0:c.size;r[4]=0;
    return 0;
}
static int stream(uint32_t *r)
{
    if(!r[1] || r[1]>MAX_HANDLES || !handles[r[1]].used)return ACCESS;
    Handle *h=handles+r[1];
    ShareDisc disc=h->disc;
    Catalogue c;
    if(r[9]==4){
        h->used=0;
        TRY(share_close(h->file));
        if(h->update && (r[2] || r[3])){
            TRY(share_info(disc,h->path,&c));
            c.load=r[2];c.exec=r[3];
            return share_change(disc,h->path,1,&c);
        }
        return 0;
    }
    if(r[9]==1 || r[9]==2){
        if(r[9]==2 && !h->update)return PROTECTED;
        if(r[9]==2)return transfer(disc,h->file,r[4],r[2],r[3],1,0);
        /* FileSwitch requests a complete last buffer even for a short
         * file. Clear the suffix so previous file contents cannot leak. */
        unsigned extent=0;
        TRY(share_extent(disc,h->file,&extent,0));
        unsigned n=r[4]<extent?extent-r[4]:0;
        if(n>r[3])n=r[3];
        if(r[3]-n>STREAM_BUFFER || !valid(r[2],r[3],1))return ACCESS;
        TRY(transfer(disc,h->file,r[4],r[2],n,0,0));
        if(n<r[3]){
            memset(block,0,r[3]-n);
            copy_block(r[2]+n,block,r[3]-n,0);
        }
        return 0;
    }
    switch(r[0]){
    case 3:
        if(!h->update || r[2]>0x7fffffff)return ACCESS;
        return share_extent(disc,h->file,&r[2],1);
    case 7:return share_extent(disc,h->file,&r[2],0);
    case 8:
        if(!h->update)return PROTECTED;
        return transfer(disc,h->file,r[2],0,r[3],1,1);
    case 9:
        TRY(share_info(disc,h->path,&c));
        r[2]=c.load;r[3]=c.exec;
        return 0;
    default:return UNSUPPORTED;
    }
}
static int file_op(uint32_t *r)
{
    ShareDisc disc;
    char path[PATH_CAP];
    Catalogue c;
    int f;
    unsigned op=r[0];
    TRY(pathname(r[1],&disc,path));
    if(op!=5 && op!=255 && (!can_write(disc) || !*path))return PROTECTED;
    TRY(share_info(disc,path,&c));
    switch(op){
    case 5: case 6:
        r[0]=c.type;
        if(c.type){
            info(disc,r,&c);
            if(op==6)return share_change(disc,path,6,&c);
        }
        return 0;
    case 255:{
        if(c.type!=1)return MISSING;
        TRY(share_open(disc,path,0,&f));
        int err=transfer(disc,f,0,r[2],c.size,0,0);
        int close_err=share_close(f);
        info(disc,r,&c);r[6]=0;
        return err?err:close_err;
    }
    case 0: case 7:{
        unsigned size=r[5]-r[4];
        if(c.type>1 || r[5]<r[4] || size>LIMIT || (!op && !valid(r[4],size,0)))return ACCESS;
        TRY(share_open(disc,path,1,&f));
        int err=transfer(disc,f,0,r[4],size,1,op==7);
        int close_err=share_close(f);
        if(err || close_err)return err?err:close_err;
        c.load=r[2];c.exec=r[3];c.attrs=3;r[6]=0;
        return share_change(disc,path,1,&c);
    }
    case 1:
        if(!c.type)return MISSING;
        c.load=r[2];c.exec=r[3];c.attrs=r[5];
        return share_change(disc,path,1,&c);
    case 8:
        if(c.type==2)return 0;
        if(c.type)return ACCESS;
        return share_change(disc,path,8,&c);
    default:return UNSUPPORTED;
    }
}

static int directory(ShareDisc disc,uint32_t *r,const char *path)
{
    unsigned count=0,left=r[5],addr=r[2],limit=4096;
    unsigned prefix=r[0]==19?29:r[0]==15?20:0;
    int offset=(int)r[4];
    if(offset< -1 || offset>1000000)return ACCESS;
    /* The metadata cache lives for this guest request only. Bound
     * each batch by the worst-case output record. If one may not fit,
     * ask for a single entry so its original offset can be restored. */
    static CatPage page;
    while(offset!=-1 && count<r[3] && limit){
        unsigned want=left/((prefix+LEAF_CAP+3)&~3u);
        if(!want)want=1;
        if(want>CAT_MAX)want=CAT_MAX;
        if(want>r[3]-count)want=r[3]-count;
        if(want>limit)want=limit;
        int old=offset;
        TRY(share_batch(disc,path,&offset,&page,want));
        if(offset==old)return ACCESS;
        limit-=page.remaining?page.remaining:1;
        while(page.remaining){
            Catalogue c;
            const char *leaf;
            if(!cat_pop(&page,&leaf,&c))return ACCESS;
            if(!share_leaf(leaf) || (c.type!=1 && c.type!=2))continue;
            unsigned n=prefix+strlen(leaf)+1;
            if(prefix)n=(n+3)&~3u;
            if(n>left){
                if(!count)return ACCESS;
                offset=old;break;
            }
            unsigned char record[LEAF_CAP+32]={0};
            if(!can_write(disc))c.attrs&=~0x22u;
            if(prefix)memcpy(record,&c,20);
            if(prefix==29 && (c.load>>20)==0xfff){
                uint32_t stamp=(c.load<<24)|(c.exec>>8);
                memcpy(record+24,&stamp,4);
                record[28]=c.exec&255;
            }
            strcpy((char *)record+prefix,leaf);
            if(addr>UINT32_MAX-n)return ACCESS;
            TRY(send_bytes(addr,record,n));
            addr+=n;left-=n;count++;
        }
        if(offset==old)break;
    }
    r[3]=count;r[4]=(uint32_t)offset;
    return 0;
}
/* Free_Register works with device IDs and FileSwitch paths, not host
 * paths. Read only the device part, including for a long filename. */
static int free_device(uint32_t addr,ShareDisc *disc)
{
    char name[32];
    unsigned start=0;
    *disc=PRIVATE_DISC;
    if(!addr || addr>UINT32_MAX-sizeof name)return ACCESS;
    for(unsigned i=0;i<sizeof name;i++){
        if((!i || !((addr+i)&4095)) && !valid(addr+i,1,0))return ACCESS;
        unsigned char c=mem_read8(addr+i);
        if(c=='.' || c<=32){
            name[i]=0;
            if(!strcasecmp(name+start,"Shared")){
                if(!shared_online)return NO_DISC;
                *disc=SHARED_DISC;
            }
            return 0;
        }
        if(c==':')start=i+1;
        name[i]=c;
    }
    return NO_DISC;
}

/* Keep FileSwitch and Free consistent. Saturate older 32-bit replies
 * instead of wrapping a large host volume to a small or empty disc. */
static uint32_t size32(uint64_t n){return n>UINT32_MAX?UINT32_MAX:(uint32_t)n;}
static int disc_space(ShareDisc disc,int wide,uint64_t *avail,uint64_t *total)
{
    TRY(share_space(disc,avail,total));
    if(!wide)*total=size32(*total);
    if(!can_write(disc))*avail=0;
    if(*avail>*total)*avail=*total;
    return 0;
}

/* Guest op 10 preserves all registers except the documented result in
 * R0 and our R9 status. R2 belongs to Free, so validate the whole buffer
 * before writing a name or the three consecutive size fields. */
static int free_op(uint32_t *r)
{
    ShareDisc disc,other;
    TRY(free_device(r[3],&disc));
    switch(r[0]){
    case 1:{
        const char *name=disc==SHARED_DISC?"Shared":disc_label;
        unsigned size=strlen(name)+1;
        TRY(send_bytes(r[2],(const unsigned char *)name,size));
        r[0]=size;
        return 0;
    }
    case 3:
        if(free_device(r[2],&other) || disc!=other)r[9]=11;
        return 0;
    case 2:case 4:{
        uint64_t avail,total;
        TRY(disc_space(disc,r[0]==4,&avail,&total));
        /* Both builds are little-endian. Free takes total, free, used. */
        if(r[0]==2){
            uint32_t words[3]={(uint32_t)total,(uint32_t)avail,(uint32_t)(total-avail)};
            return send_bytes(r[2],(const unsigned char *)words,sizeof words);
        }
        uint64_t sizes[3]={total,avail,total-avail};
        TRY(send_bytes(r[2],(const unsigned char *)sizes,sizeof sizes));
        r[0]=0;
        return 0;
    }
    default:return UNSUPPORTED;
    }
}

static int func(uint32_t *r)
{
    ShareDisc disc=PRIVATE_DISC,other;
    char path[PATH_CAP],dest[PATH_CAP];
    Catalogue c;
    switch(r[0]){
    case 0:
        TRY(pathname(r[1],&disc,path));
        TRY(share_info(disc,path,&c));
        return c.type==2?0:MISSING;
    case 8:
        TRY(pathname(r[1],&disc,path));
        TRY(pathname(r[2],&other,dest));
        /* Let FileSwitch fall back to a copy for a move between discs. */
        if(disc!=other){r[1]=1;return 0;}
        if(!can_write(disc) || !*path || !*dest)return PROTECTED;
        TRY(share_info(disc,dest,&c));
        if(c.type){r[1]=1;return 0;}
        TRY(share_rename(disc,path,dest));
        r[1]=0;return 0;
    case 14:case 15:case 19:
        TRY(pathname(r[1],&disc,path));
        TRY(share_info(disc,path,&c));
        if(c.type!=2)return MISSING;
        return directory(disc,r,path);
    case 16:
        /* FileSwitch has already closed the files. HostFS has no device
         * to park or buffers left to flush. Stay registered for restart. */
        return 0;
    case 23:
        if(r[2]){
            TRY(string_at(r[2],path,sizeof path));
            if(!strcasecmp(path,"Shared") && shared_online)disc=SHARED_DISC;
            else if(!private_label(path))return NO_DISC;
        }
        r[2]=r[4];
        const char *label=disc==SHARED_DISC?"Shared":disc_label;
        unsigned length=strlen(label);
        if(!r[4]){r[4]=length;return 0;}
        if(r[6]<=length)return ACCESS;
        TRY(send_bytes(r[4],(const unsigned char *)label,length+1));
        r[4]=0;return 0;
    case 24:r[4]=UINT32_MAX;return 0;
    case 27:r[2]=0;return 0;
    case 30:case 35:{
        uint64_t avail,total;
        if(r[1])TRY(pathname(r[1],&disc,path));
        TRY(disc_space(disc,r[0]==35,&avail,&total));
        if(r[0]==30){r[0]=avail;r[1]=avail;r[2]=total;}
        else {r[0]=avail;r[1]=avail>>32;r[2]=size32(avail);r[3]=total;r[4]=total>>32;}
        return 0;
    }
    default:return UNSUPPORTED;
    }
}
#include "handoff.h"
HOST_ARG(hostfs,ARMul_State *)
void hostfs(ARMul_State *state)
{
    TO_HOST(hostfs,state);
    uint32_t *r=state->Reg;
    int err;
    if(r[9]==UINT32_MAX){
        hostfs_reset();
        if(hostfs_enabled && r[0]==3){
            hostfs_registered=1;
            r[0]=UINT32_MAX;
            rpclog("HostFS protocol 3 registered\n");
        }else r[0]=0;
        return;
    }
    /* Do not let the Filer's idle label check replace useful Inspector data. */
    if(r[9]!=8){
        hostfs_calls++;
        hostfs_last_op=r[9];hostfs_last_reason=r[0];
    }
    /* Synchronous FileSwitch work stops the emulated CPU. Measure on
     * core 0, including open/close and catalogue updates for whole files. */
    int timed=(r[9]==5 && (r[0]==0 || r[0]==7 || r[0]==255)) ||
              r[9]==1 || r[9]==2 || (r[9]==3 && r[0]==8);
    unsigned begin=timed?io_now():0;
    if(!hostfs_registered)err=ACCESS;
    else switch(r[9]){
        case 0:err=open_file(r);break;
        case 1:case 2:case 3:case 4:err=stream(r);break;
        case 5:err=file_op(r);break;
        case 6:err=func(r);break;
        case 8:case 9:err=disc_name_op(r);break;
        case 10:err=free_op(r);break;
        default:err=UNSUPPORTED;
    }
    if(timed){
        unsigned cs=io_now()-begin;
        /* Don't replay long host stalls or a clock discontinuity. */
        if(cs>100-hostfs_pending_cs)cs=100-hostfs_pending_cs;
        hostfs_pending_cs+=cs;
        hostfs_elapsed_cs+=cs;
    }
    if(err){
        hostfs_last_error=err;
        if(hostfs_errors++<10)
            rpclog("HostFS op %u reason %u error %02x\n",(unsigned)r[9],(unsigned)r[0],err);
        r[9]=err;
    }
}
