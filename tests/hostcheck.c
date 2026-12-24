/* SPDX-License-Identifier: GPL-2.0-or-later
 * Exercise the native port's guest API directly. Only run in the fixtures
 * created by hostcheck.py or in a disposable native lab. */
#include "platform.h"
#include "mem.h"
#include "hostfs.h"
#include "share.h"
#include "profile.h"
#include "podules.h"
#ifdef __riscos__
#include <unixlib/local.h>
#include <kernel.h>
#include <swis.h>
int __riscosify_control=__RISCOSIFY_NO_PROCESS;
#endif
static unsigned NAME=0x10001000u,BUF=0x10002000u,ALT=0x10003000u;
#define CHECK(cond) do { if(!(cond))fatal("check failed at %d, op=%u error=%u",__LINE__,op,(unsigned)r[9]); }while(0)
static unsigned op;
static uint32_t r[16];
static ARMul_State state={r};
void trace_line(const char *s){fputs(s,stdout);}
void report_error(const char *s){fprintf(stderr,"%s\n",s);}
static void put(unsigned a,const char *s)
{
    do {mem_write8(a++,*s);} while(*s++);
}
static unsigned card(unsigned offset)
{
    return podules_read8(0,PODULE_IO_TYPE_EASI,4*offset);
}
static uint32_t word(unsigned off)
{
    return card(off)|(card(off+1)<<8)|(card(off+2)<<16)|(card(off+3)<<24);
}
static int call(unsigned operation,unsigned reason,unsigned handle,unsigned buf,unsigned n,unsigned offset)
{
    memset(r,0,sizeof r);
    r[0]=reason;r[1]=handle;r[2]=buf;r[3]=n;r[4]=offset;
    op=r[9]=operation;
    hostfs(&state);
    return r[9]>=0xb0?r[9]:0;
}
static void reg(void)
{
    call(UINT32_MAX,3,0,0,0,0);
    CHECK(r[0]==UINT32_MAX && hostfs_registered);
}
/* Count single-entry pages so that skips, offsets and all three
 * FSEntry_Func formats are checked, including the last entry. */
static void names_trial(void)
{
#ifdef __riscos__
    int type=0;
    _swix(OS_File,_INR(0,1)|_OUT(0),17,"<NRPX$Dir>.HostFS.Data/zip",&type);
    printf("Native ZIP object type %d\n",type);
    fflush(stdout);
#endif
    Catalogue image={0xfffddc12u,0x34567890u,22,3,3};
    share_catalogue(&image);
    CHECK(image.type==1 && image.load==0xfffddc12u && image.exec==0x34567890u &&
          image.size==22 && image.attrs==3);
    CHECK(share_leaf("41[Lat1]") && share_leaf("42[646IRV]") &&
          share_leaf("a\240b") && share_leaf("Caf\351") && share_leaf("Data/zip"));
    for(unsigned format=14;format<=19;format+=(format==14?1:4)){
        unsigned offset=0,found=0,loops=0;
        put(NAME,"$");
        do{
            memset(r,0,sizeof r);
            r[0]=format;r[1]=NAME;r[2]=BUF;r[3]=1;r[4]=offset;r[5]=512;r[9]=op=6;
            hostfs(&state);
            CHECK(r[9]==6 && r[3]<=1 && r[4]!=offset && ++loops<=64);
            offset=r[4];
            if(!r[3])continue;
            unsigned prefix=format==14?0:format==15?20:29;
            char leaf[LEAF_CAP];
            unsigned i=0;
            do {CHECK(i<LEAF_CAP);leaf[i]=mem_read8(BUF+prefix+i);} while(leaf[i++]);
            int is_table=!strcmp(leaf,"41[Lat1]");
            int is_zip=!strcmp(leaf,"Data/zip");
            if(!is_table && !is_zip)continue;
            unsigned bit=is_table?1:2;
            CHECK(!(found&bit));found|=bit;
            if(prefix){
                CHECK(mem_read32(BUF+16)==1);
                CHECK(mem_read32(BUF+8)==(is_table?192:22));
#ifdef __riscos__
                if(is_zip)CHECK((mem_read32(BUF)>>8)==0xfffddc);
#endif
            }
        }while(offset!=UINT32_MAX);
        CHECK(found==3);
    }
    put(NAME,"$.41[Lat1]");
    CHECK(!call(5,255,NAME,BUF,0,0) && r[4]==192);
    for(unsigned i=0;i<96;i++)CHECK(mem_read8(BUF+2*i)==160+i && !mem_read8(BUF+2*i+1));
    put(NAME,"$.Data/zip");
    CHECK(!call(5,5,NAME,0,0,0) && r[0]==1 && r[4]==22);
    CHECK(!call(0,0,NAME,0,0,0) && r[1]);
    unsigned handle=r[1];
    CHECK(!call(1,0,handle,BUF,22,0) && mem_read32(BUF)==0x06054b50);
    CHECK(!call(4,0,handle,0,0,0));
    CHECK(call(6,0,NAME,0,0,0)==MISSING);
    put(NAME,"$.Data/zip.child");
    CHECK(call(5,5,NAME,0,0,0) || !r[0]);
    puts("PASS Unicode table, ZIP file, catalogue formats and offsets");
}
static void write_trial(void)
{
    put(NAME,"$.Fixture");
    CHECK(!call(5,5,NAME,0,0,0) && !r[0]);
    CHECK(!call(5,8,NAME,0,0,0));
    put(NAME,"$.Fixture.Sample");
    put(BUF,"native-data");
    r[0]=0;r[1]=NAME;r[2]=0xffffff5c;r[3]=0x10203040;r[4]=BUF;r[5]=BUF+11;r[9]=5;
    hostfs(&state);
    CHECK(r[9]==5);
    CHECK(!call(5,5,NAME,0,0,0) && r[0]==1 && r[4]==11 && (r[2]>>8)==0xffffff);
    r[0]=1;r[1]=NAME;r[2]=0xfffabc5c;r[3]=0x10203040;r[5]=3;r[9]=5;
     hostfs(&state);
     CHECK(r[9]==5);
     CHECK(!call(5,5,NAME,0,0,0) && (r[2]>>8)==0xfffabc);
     CHECK(!call(0,2,NAME,0,0,0));
    unsigned h=r[1];
    CHECK(!call(2,0,h,BUF,6,5));
    CHECK(!call(3,3,h,10,0,0));
    CHECK(!call(4,0,h,0,0,0));
    /* Test real native, packed OS_GBPB catalogue output. */
    put(ALT,"$.Fixture.Other");
    CHECK(!call(5,8,ALT,0,0,0));
    put(NAME,"$.Fixture");
    unsigned calls=catalogue_calls;
    r[0]=15;r[1]=NAME;r[2]=BUF;r[3]=16;r[4]=0;r[5]=4096;r[9]=6;
    hostfs(&state);
    CHECK(r[9]==6 && r[3]==2 && catalogue_calls-calls<=2);
    CHECK(!call(5,6,ALT,0,0,0));
    put(NAME,"$.Fixture.Sample");
    puts("PASS packed native HostFS catalogue");
    put(ALT,"$.Fixture.Moved");
    CHECK(!call(6,8,NAME,ALT,0,0) && !r[1]);
    CHECK(!call(5,255,ALT,BUF,0,0) && r[4]==10 && mem_read8(BUF+5)=='n');
    CHECK(!call(5,6,ALT,0,0,0));
    put(NAME,"$.Fixture");
    CHECK(!call(5,6,NAME,0,0,0));
    puts("PASS native write trial");
}
/* Free's private stack is not available to the filing system. Exercise
 * the register-only callback with live values in all the other registers. */
static void free_trial(void)
{
    put(NAME,"HostFS::sHaReD.$");
    for(unsigned reason=1;reason<=4;reason++){
        for(unsigned j=0;j<16;j++)r[j]=0x4000+j;
        r[0]=reason;r[1]=0x99;r[2]=BUF;r[3]=NAME;r[9]=op=10;
        unsigned bytes=reason==1?7:reason==2?12:reason==3?0:24;
        if(reason==3)put(BUF,":Shared.$.Test");
        mem_write8(BUF-1,0xfe);mem_write8(BUF+bytes,reason==3?':':0xfd);
        hostfs(&state);
        CHECK(r[9]==10 && r[0]==(reason==1?7:reason==4?0:reason));
        CHECK(r[1]==0x99 && r[2]==BUF && r[3]==NAME);
        for(unsigned j=4;j<16;j++)if(j!=9)CHECK(r[j]==0x4000+j);
        CHECK(mem_read8(BUF-1)==0xfe && mem_read8(BUF+bytes)==(reason==3?':':0xfd));
        if(reason==1)for(unsigned j=0;j<7;j++)CHECK(mem_read8(BUF+j)=="Shared"[j]);
        if(reason==2)CHECK(!mem_read32(BUF+4) && mem_read32(BUF)==mem_read32(BUF+8));
        if(reason==4){
            CHECK(!mem_read32(BUF+8) && !mem_read32(BUF+12));
            CHECK(mem_read32(BUF)==mem_read32(BUF+16) && mem_read32(BUF+4)==mem_read32(BUF+20));
        }
    }
    put(BUF,":HostFS.$");
    CHECK(!call(10,3,0x99,BUF,NAME,0) && r[9]==11);
    CHECK(call(10,4,0x99,0xfffffff0,NAME,0)==ACCESS);
    CHECK(call(10,1,0x99,BUF,0xfffffff0,0)==ACCESS);
    puts("PASS Free device match, registers, buffer guards and both size formats");
}
/* Only in the temporary two-disc fixture. The same filename must keep
 * distinct data, attributes and permissions even with interleaved handles. */
static void common_trial(void)
{
    CHECK(shared_online && !shared_writable);
    free_trial();
    put(NAME,"sHaReD");
    CHECK(!call(6,23,0,NAME,0,0) && r[4]==6);
    memset(r,0,sizeof r);
    r[9]=6;r[0]=23;r[2]=NAME;r[4]=BUF;r[6]=7;hostfs(&state);
    CHECK(r[9]==6 && r[2]==BUF && r[4]==0);
    for(unsigned j=0;j<7;j++)CHECK(mem_read8(BUF+j)=="Shared"[j]);
    mem_write8(BUF+6,0xa5);
    r[9]=6;r[0]=23;r[2]=NAME;r[4]=BUF;r[6]=6;hostfs(&state);
    CHECK(r[9]==ACCESS && mem_read8(BUF+6)==0xa5);
    put(NAME,"SharedX");CHECK(call(6,23,0,NAME,0,0)==NO_DISC);
    put(NAME,":sHaReD.$");CHECK(!call(6,0,NAME,0,0,0));
    CHECK(!call(6,30,NAME,0,0,0) && r[0]==0);
    CHECK(!call(6,35,NAME,0,0,0) && r[0]==0);
    for(unsigned fmt=14;fmt<=19;fmt=fmt==14?15:fmt+4){
        memset(r,0,sizeof r);
        r[0]=fmt;r[1]=NAME;r[2]=BUF;r[3]=16;r[5]=512;r[9]=6;
        hostfs(&state);
        CHECK(r[9]==6 && r[3]>=1);
    }
    const char *bad[]={":Shared.$.^.Choices",":Shared.$.<Dir>",":Shared.$..Welcome",
        ":Shared.$.Bad:Leaf",":SharedX.$",":Shared.$.*",":Shared.$.//",":Shared.$.$"};
    for(unsigned j=0;j<sizeof bad/sizeof bad[0];j++){
        put(NAME,bad[j]);CHECK(call(5,5,NAME,0,0,0));
    }
    put(NAME,":Shared.$.Welcome");
    CHECK(!call(5,5,NAME,0,0,0) && r[0]==1 && !(r[5]&0x22));
    CHECK(call(0,2,NAME,0,0,0)==PROTECTED);
    CHECK(call(5,6,NAME,0,0,0)==PROTECTED);
    CHECK(!call(0,0,NAME,0,0,0) && r[1]);
    unsigned shared=r[1];
    put(ALT,"$.Welcome");
    CHECK(!call(0,0,ALT,0,0,0) && r[1]);
    unsigned local=r[1];
    CHECK(local!=shared);
    CHECK(!call(1,0,shared,BUF,1,0) && mem_read8(BUF)=='s');
    CHECK(!call(1,0,local,BUF,1,0) && mem_read8(BUF)=='h');
    CHECK(!call(3,9,shared,0,0,0));
    CHECK(!call(4,0,local,0,0,0) && !call(4,0,shared,0,0,0));
    CHECK(!call(6,8,ALT,NAME,0,0) && r[1]!=0);
    CHECK(!call(6,8,NAME,ALT,0,0) && r[1]!=0);
    put(NAME,":Shared.$.Apps.!Tool.!Run");
    CHECK(!call(5,255,NAME,BUF,0,0) && r[4]==4 && mem_read8(BUF)=='t');
    put(NAME,":HostFS.$.Apps");
    CHECK(!call(5,5,NAME,0,0,0) && r[0]==0);
    puts("PASS Shared paths, disc names, isolation, copies, protected writes and concurrent reads");
}
#ifdef __riscos__
/* Two disposable profiles under a private NRPX$Dir. */
static void shared_write_trial(void)
{
    CHECK(share_writable && !shared_writable);
    CHECK(profile_create("First") && profile_type(profile.shared_ro)==0);
    CHECK(share_start() && shared_writable && !share_writable);
    /* ROMark uses whole-file OS_File create, load, save and delete.
     * Check both sides of an unaligned SIMM boundary on a 256 MB guest. */
    if(BUF==0x17fffffcu){
        unsigned bytes=8u<<20;
        put(NAME,":Shared.$.ROMTest");
        mem_write8(BUF-1,0x57);mem_write8(BUF+bytes,0x76);
        memset(r,0,sizeof r);
        r[9]=5;r[0]=7;r[1]=NAME;r[2]=0xfffffd5c;r[5]=bytes;
        hostfs(&state);CHECK(r[9]==5);
        CHECK(!call(5,255,NAME,BUF,0,0) && r[4]==bytes);
        for(unsigned i=0;i<bytes;i+=4093){
            CHECK(!mem_read8(BUF+i));
            mem_write8(BUF+i,(unsigned char)(i+65));
        }
        memset(r,0,sizeof r);
        r[9]=5;r[1]=NAME;r[2]=0xffffff5c;r[4]=BUF;r[5]=BUF+bytes;
        hostfs(&state);CHECK(r[9]==5);
        for(unsigned i=0;i<bytes;i+=4093)mem_write8(BUF+i,0);
        CHECK(!call(5,255,NAME,BUF,0,0) && r[4]==bytes);
        for(unsigned i=0;i<bytes;i+=4093)
            CHECK(mem_read8(BUF+i)==(unsigned char)(i+65));
        CHECK(mem_read8(BUF-1)==0x57 && mem_read8(BUF+bytes)==0x76);
        CHECK(!call(5,6,NAME,0,0,0));
        puts("PASS Shared 8 MB create, load, save, reload and delete across SIMMs");
    }
    put(NAME,":Shared.$.TestFile");
    CHECK(!call(0,1,NAME,0,0,0) && r[1]);
    unsigned h=r[1];
    put(BUF,"shared");
    CHECK(!call(2,0,h,BUF,6,0));
    put(ALT,"$.TestFile");
    CHECK(call(0,1,ALT,0,0,0)==PROTECTED);
    CHECK(!call(4,0,h,0xffffff5c,0x10203040,0));
    CHECK(!call(5,5,NAME,0,0,0) && r[4]==6 && r[2]==0xffffff5c);
    put(ALT,":shared.$.NewName");
    CHECK(!call(6,8,NAME,ALT,0,0) && !r[1]);
    CHECK(profile_create("Second") && share_start() && shared_writable && !share_writable);
    CHECK(!call(0,2,ALT,0,0,0) && r[1]);
    h=r[1];
    put(BUF,"S");
    CHECK(!call(2,0,h,BUF,1,0) && !call(4,0,h,0,0,0));
    CHECK(profile_write(profile.shared_ro,"",0) && share_start() && !shared_writable && !share_writable);
    CHECK(!call(5,255,ALT,BUF,0,0) && r[4]==6 && mem_read8(BUF+5)=='d');
    CHECK(call(5,6,ALT,0,0,0)==PROTECTED);
    put(NAME,":HostFS.$.NewName");CHECK(!call(5,5,NAME,0,0,0) && !r[0]);
    CHECK(profile_select("First") && share_start() && shared_writable);
    CHECK(!call(5,255,ALT,BUF,0,0) && r[4]==6 && mem_read8(BUF)=='S');
    CHECK(profile_select("Second") && share_start() && !shared_writable);
    CHECK(call(0,2,ALT,0,0,0)==PROTECTED);
    CHECK(profile_select("First") && share_start() && shared_writable);
    CHECK(!call(5,6,ALT,0,0,0));
    puts("PASS two default writers, per-machine SharedRO retained on reload");
    CHECK(profile_select("Default") && share_start() && !shared_writable && share_writable);
    puts("PASS named machines share one drive with independent permissions, metadata and rename");
}
#endif
int main(int argc,char **argv)
{
    if(argc<2)return 2;
    int high=argc>=3 && !strcmp(argv[argc-1],"256");
    if(high){ NAME=0x1c001000u;BUF=0x17fffffcu;ALT=0x1fffffc0u; }
    start_machine(argv[1],NULL,high?256:16,Model_RPCSA110,30,high?8:2);
    CHECK(hostfs_enabled && !hostfs_registered);
    CHECK(card(1)==3 && card(16)==0xf5 && card(24)==0x81 && card(32)==0x81);
    CHECK(call(5,5,NAME,0,0,0)==ACCESS);
    call(UINT32_MAX,2,0,0,0,0);
    CHECK(!hostfs_registered);
    CHECK(call(6,16,0,0,0,0)==ACCESS);
    reg();
    if(argc>=3 && !strcmp(argv[2],"labels")){
        CHECK(!call(8,BUF,11,0,0,0) && r[1]==6 && mem_read8(BUF)=='H');
        put(NAME,"Work");
        CHECK(call(9,NAME,0,0,0,0)==PROTECTED);
        /* Permit only the label operation in this disposable fixture. */
        share_writable=1;
        CHECK(!call(9,NAME,0,0,0,0));
        CHECK(call(8,BUF,4,0,0,0)==ACCESS);
        CHECK(!call(8,BUF,5,0,0,0) && r[1]==4 && mem_read8(BUF)=='W' && mem_read8(BUF+4)==0);
        const char *bad[]={"","sHArEd","a.b","^","a:b","a|b","abcdefghijk"};
        for(unsigned i=0;i<sizeof bad/sizeof *bad;i++){
            put(NAME,bad[i]);CHECK(call(9,NAME,0,0,0,0)==BAD_LABEL);
        }
        /* A blocked profile save must not appear to be a syntax error,
           change the active label or overwrite the pending file. */
        CHECK(profile_write(APP "DiscNameNew","pending",7));
        put(NAME,"Backup-1_A");CHECK(call(9,NAME,0,0,0,0)==ACCESS);
        CHECK(!call(8,BUF,11,0,0,0) && r[1]==4 && mem_read8(BUF)=='W');
        CHECK(!remove(APP "DiscNameNew"));
        CHECK(!call(9,NAME,0,0,0,0));
        CHECK(!call(8,BUF,11,0,0,0) && r[1]==10 && mem_read8(BUF+10)==0);
        put(NAME,"HostFS");
        CHECK(!call(10,1,0x99,BUF,NAME,0) && r[0]==11);
        for(unsigned j=0;j<11;j++)CHECK(mem_read8(BUF+j)=="Backup-1_A"[j]);
        put(NAME,"Work");CHECK(!call(9,NAME,0,0,0,0));
        put(NAME,"work");CHECK(!call(6,23,0,NAME,0,0) && r[4]==4);
        put(NAME,"HostFS");CHECK(!call(6,23,0,NAME,0,0) && r[4]==4);
        CHECK(profile_create("Other"));
        hostfs_init();reg();CHECK(!call(8,BUF,11,0,0,0) && r[1]==6);
        CHECK(profile_select("Default"));
        hostfs_init();reg();CHECK(!call(8,BUF,11,0,0,0) && r[1]==4);
        puts("PASS per-machine disc labels");
        return 0;
    }
    if(argc>=3 && !strcmp(argv[2],"shutdown")){
        int writable=share_writable,common=shared_writable;
        CHECK(!!shared_online==high);
        for(unsigned n=0;n<2;n++){
            /* FileSwitch supplies no pathname or other arguments. */
            unsigned errors=hostfs_errors;
            CHECK(!call(6,16,UINT32_MAX,0,0,0));
            CHECK(hostfs_errors==errors && hostfs_registered && hostfs_enabled);
            CHECK(share_writable==writable && shared_writable==common);
            put(NAME,":HostFS.$.Welcome");
            CHECK(!call(5,5,NAME,0,0,0) && r[0]==1 && r[4]==5);
            if(high){
                put(NAME,":Shared.$.Welcome");
                CHECK(!call(5,5,NAME,0,0,0) && r[0]==1 && r[4]==6);
            }
        }
        CHECK(call(6,UINT32_MAX,0,0,0,0)==UNSUPPORTED);
        puts("PASS HostFS shutdown and subsequent access");
        return 0;
    }
    if(argc>=3 && !strcmp(argv[2],"both")){
        common_trial();
#ifdef __riscos__
        shared_write_trial();
#else
        if(high){
            unsigned bytes=8u<<20;
            put(NAME,":Shared.$.Bulk");
            mem_write8(BUF-1,0x57);mem_write8(BUF+bytes,0x76);
            CHECK(!call(5,255,NAME,BUF,0,0) && r[4]==bytes);
            for(unsigned i=0;i<bytes;i+=4093)CHECK(mem_read8(BUF+i)==(i&255));
            CHECK(mem_read8(BUF-1)==0x57 && mem_read8(BUF+bytes)==0x76);
            CHECK(call(5,255,NAME,0xfffff000u,0,0)==ACCESS);
            CHECK(call(5,255,NAME,0x03000000u,0,0)==ACCESS);
            puts("PASS Shared 8 MB load, guards and invalid ranges");
        }
        put(NAME,":Shared.$.Link");
        CHECK(!call(5,5,NAME,0,0,0) && !r[0]);
#endif
        return 0;
    }
    if(argc>=3 && !strcmp(argv[2],"names")){
        names_trial();
        return 0;
    }
    if(argc>=3 && !strcmp(argv[2],"write")){
        CHECK(share_writable);
        write_trial();
        puts("PASS HostFS write, rename and reload");
        return 0;
    }
    CHECK(!share_writable);
    names_trial();
    for(unsigned n=0;n<2;n++){
        unsigned off=word(44+n*8);
        CHECK(card(40+n*8)==0x81 && !(off&3));
        CHECK(card(off+word(off+16))=='A'+n);
    }
    CHECK(!card(56));
    const char *bad[]={"$.^","$.^.!Run","$.<Dir>","$.@","$.a..b","$.#",
      "$.A.*","$.%","$.&","$.//","$.A.<Var>","$.a b","$.a:foo","$.","other",":ADFS.$","$.a|b","$.a\\b","$.$"};
    for(unsigned i=0;i<sizeof bad/sizeof bad[0];i++){
        put(NAME,bad[i]);
        CHECK(call(5,5,NAME,0,0,0));
    }
    CHECK(call(5,5,0xfffffffa,0,0,0));
    CHECK(call(5,5,0x03000000,0,0,0));
    put(NAME,"$.Link");
    CHECK(!call(5,5,NAME,0,0,0) && r[0]==0);
    put(NAME,"$.Hard");
    CHECK(!call(5,5,NAME,0,0,0) && r[0]==0);
    put(NAME,":HostFS.$.welcome");
    CHECK(!call(5,5,NAME,0,0,0) && r[0]==1 && r[4]==5);
    CHECK(call(5,6,NAME,0,0,0)==PROTECTED);
    CHECK(call(0,2,NAME,0,0,0)==PROTECTED);
    CHECK(!call(0,0,NAME,0,0,0) && r[1]);
    unsigned h=r[1];
    CHECK(call(1,0,UINT32_MAX,BUF,5,0)==ACCESS);
    CHECK(call(1,0,h,BUF,UINT32_MAX,0)==ACCESS);
    CHECK(call(1,0,h,0xfffffffe,5,0)==ACCESS);
    CHECK(call(1,0,h,high?0x1ffffffcu:0x17fffffcu,5,0)==ACCESS);
    CHECK(call(2,0,h,BUF,5,0)==PROTECTED);
    mem_write8(BUF+1023,123);
    CHECK(!call(1,0,h,BUF,1024,0) && !mem_read8(BUF+1023));
    CHECK(call(1,0,h,BUF,1030,0)==ACCESS);
    mem_write8(BUF+5,123);
    CHECK(!call(1,0,h,BUF,1024,0) && mem_read8(BUF)=='h' && !mem_read8(BUF+5));
    CHECK(!call(4,0,h,0,0,0));
    CHECK(call(4,0,h,0,0,0)==ACCESS);
    CHECK(!call(0,0,NAME,0,0,0));
    h=r[1];
    resetrpc();
    CHECK(!hostfs_registered && card(40)==0x81);
    reg();
    CHECK(call(1,0,h,BUF,1,0)==ACCESS);
    puts("PASS HostFS bounds, links, write protection, padded reads, reset and podule order");
    return 0;
}
