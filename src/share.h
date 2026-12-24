/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef NRPC_SHARE_H
#define NRPC_SHARE_H
#include <stdint.h>
#define PATH_CAP 512
#define LEAF_CAP 256
/* FileSwitch catalogue order */
typedef struct { uint32_t load,exec,size,attrs,type; } Catalogue;
/* FileSwitch type 3 is a file with a host image filing system.
 * Present its underlying bytes to the guest, preserving all metadata. */
static inline void share_catalogue(Catalogue *c)
{
    if(c->type==3)c->type=1;
}
enum { ACCESS=0xbd, BUSY=0xc2, FULL=0xc6, PROTECTED=0xc9, BAD_LABEL=0xcc,
       NO_DISC=0xd4, MISSING=0xd6, UNSUPPORTED=255 };
typedef enum { PRIVATE_DISC, SHARED_DISC } ShareDisc;
extern int share_writable,shared_writable,shared_online,shared_icon;
static inline int can_write(ShareDisc disc) {
    return disc==SHARED_DISC ? shared_online && shared_writable : share_writable;
}
int share_start(void);
int share_info(ShareDisc disc,const char *path,Catalogue *c);
enum { CAT_MAX=16, CAT_BYTES=CAT_MAX*(20+LEAF_CAP) };
typedef struct { uint32_t data[CAT_BYTES/4]; unsigned used,remaining; } CatPage;
int share_batch(ShareDisc disc,const char *path,int *offset,CatPage *page,unsigned want);
extern unsigned catalogue_calls;
static inline int cat_pop(CatPage *p,const char **leaf,Catalogue *c){
    if(!p->remaining || p->used>CAT_BYTES-24 || (p->used&3))return 0;
    const char *at=(const char *)p->data+p->used;
    unsigned n=0,space=CAT_BYTES-p->used-20;
    while(n<LEAF_CAP && n<space && at[20+n])n++;
    if(n>=space || n>=LEAF_CAP)return 0;
    for(unsigned i=0;i<20;i++)((unsigned char *)c)[i]=(unsigned char)at[i];
    share_catalogue(c);*leaf=at+20;
    p->used+=(20+n+4)&~3u;
    --p->remaining;
    return 1;
}
int share_open(ShareDisc disc,const char *path,int mode,int *file);
int share_close(int file);
int share_io(ShareDisc disc,int file,unsigned pos,void *buf,unsigned size,int writing);
int share_extent(ShareDisc disc,int file,unsigned *size,int setting);
int share_change(ShareDisc disc,const char *path,unsigned reason,Catalogue *c);
int share_rename(ShareDisc disc,const char *path,const char *dest);
int share_space(ShareDisc disc,uint64_t *avail,uint64_t *total);
int share_leaf(const char *name);
#endif
