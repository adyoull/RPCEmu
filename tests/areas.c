/* SPDX-License-Identifier: GPL-2.0-or-later
 * Private test. Link in place of mem.o to inspect its allocation descriptors.
 * Run only in a disposable lab with a synthetic ROM and empty machine folder.
 */
#include "../src/mem.c"
#include "platform.h"
#include "hostfs.h"
#include <stdio.h>
#ifdef __riscos__
#include <unixlib/local.h>
int __riscosify_control = __RISCOSIFY_NO_PROCESS;
#endif
void trace_line(const char *s) { (void)s; }
void report_error(const char *s) { printf("ERROR %s\n",s); fflush(stdout); }
#define CHECK(x) do { if(!(x)) fatal("FAIL line %d: %s",__LINE__,#x); } while(0)
static int ids[3],done;
static void after_release(void)
{
    if(!done)return;
    if(simm0.bytes||simm1.bytes||video.bytes){puts("FAIL allocations retained");return;}
#ifdef __riscos__
    for(int i=0;i<3;i++){
        if(!_swix(OS_DynamicArea,_INR(0,1),2,ids[i])){
            puts("FAIL live OS area after quit");
            return;
        }
    }
#endif
    puts("PASS release on exit");
}
static void check_area(GuestArea *p, unsigned mb)
{
    CHECK(p->bytes==(mb<<20));
    if(!mb){CHECK(!p->base && p->id==-1);return;}
    CHECK(p->base!=NULL);
#ifdef __riscos__
    unsigned bytes;
    void *base;
    CHECK(!_swix(OS_DynamicArea,_INR(0,1)|_OUT(2)|_OUT(3),2,p->id,&bytes,&base));
    CHECK(bytes==p->bytes && base==p->base);
#endif
}
int main(int argc,char **argv)
{
    if(argc!=2)return 2;
    CHECK(atexit(after_release)==0);
    hostfs_skip=0;
    start_machine(argv[1],NULL,32,Model_RPCSA110,30,2);
    CHECK(simm0.bytes==(32u<<20) && !simm1.bytes && video.bytes==(2u<<20));
    const unsigned sizes[]={16,32,64,128,256,16,256};
    for(unsigned i=0;i<sizeof sizes/sizeof sizes[0];i++){
        unsigned mb=sizes[i], first=mb>128 ? 128 : mb;
        for(unsigned v=2;v<=8;v*=4){
            config.mem_size=mb;config.vram_size=v;
            resetrpc();
            check_area(&simm0,first);check_area(&simm1,mb-first);check_area(&video,v);
            CHECK(ram00==simm0.base && ram01==ram00+(first<<17));
            CHECK(ram1==simm1.base && vram==video.base);
            CHECK(mem_rammask==(first<<19)-1 && mem_vrammask==(v<<20)-1);
            for(unsigned n=0;n<2;n++){
                uint32_t base=n ? 0x14000000 : 0x10000000;
                mem_write32(base+mem_rammask-3,0x5010+n);
            }
            CHECK(mem_read32(0x10000000+mem_rammask-3)==0x5010);
            CHECK(mem_read32(0x14000000+mem_rammask-3)==0x5011);
            mem_write32(0x02000000+mem_vrammask-3,0x8475);
            CHECK(mem_read32(0x02000000+mem_vrammask-3)==0x8475);
            CHECK(mem_read32(0x02fffffc)==0x8475);
            if(ram1){mem_write32(0x1ffffffc,0x7821);CHECK(mem_read32(0x1ffffffc)==0x7821);}
            ids[0]=simm0.id;ids[1]=simm1.id;ids[2]=video.id;
            uint32_t *old0=ram00,*old1=ram1,*oldv=vram;
            resetrpc();
            CHECK(ram00==old0 && ram1==old1 && vram==oldv);
            CHECK(ids[0]==simm0.id && ids[1]==simm1.id && ids[2]==video.id);
            CHECK(!mem_read32(0x10000000+mem_rammask-3));
            CHECK(!mem_read32(0x14000000+mem_rammask-3));
            CHECK(mem_read32(0x02fffffc)==0x8475);
            if(ram1)CHECK(!mem_read32(0x1ffffffc));
            printf("PASS RAM %u VRAM %u MB, reset, mirrors, mapping\n",mb,v);
            fflush(stdout);
        }
    }
    /* During a mode change the old sprite, its comparison buffer and the
     * new sprite may coexist. Exercise that peak plus an extra 8 MB. */
    CHECK(frame_resize(2048,1535));
    volatile unsigned char *prev=malloc(12u<<20),*spare=malloc(8u<<20);
    CHECK(prev && spare);
    for(unsigned j=0;j<(12u<<20);j+=4096)prev[j]=5;
    for(unsigned j=0;j<(8u<<20);j+=4096)spare[j]=9;
    uint32_t *pixels=frame_resize(2048,1536);
    CHECK(pixels);
    pixels[2048*1536-1]=0x42;
    CHECK(prev[0]==5 && spare[0]==9 && frame->pixels[2048*1536-1]==0x42);
    free((void *)prev);free((void *)spare);
    puts("PASS maximum frame resize, previous image and 8 MB spare");
    done=1;
    return 0;
}
