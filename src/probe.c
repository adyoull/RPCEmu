/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "platform.h"
#include <time.h>
#include "arm.h"
#include "input.h"
#include "input_trial.h"
#include "hostfs.h"
#include "net.h"
#ifdef ACCESS_LOOP_TEST
#include "access.h"
#endif
#include "ide.h"
#include "idle.h"
#include "mem.h"
#include "vidc20.h"
#include "iomd.h"
/* Exercise a 32 bpp frame ending exactly at the last installed byte.
 * The second pass should redraw a change in the final page alone. */
static void test_scanout(unsigned mb) {
    unsigned pixels=mb*262144u, x=mb==8?2048:1024, y=pixels/x;
    uint32_t base=0x02000000, end=base+pixels*4;
    writevidc20(0x83000000);writevidc20(0x84000000|x);
    writevidc20(0x93000000);writevidc20(0x94000000|y);
    writevidc20(0xe0000000|(6<<5));
    writevidc20(0x10000000);
    for(unsigned i=0;i<256;i++)writevidc20(i*0x010101u);
    iomd.vidinit=iomd.vidstart=base;
    iomd.vidend=end-2048;
    iomd.vidcr=0x20;
    mem_write32(end-4,0xfe112233);
    drawscr();
    if(!frame || width!=(int)x || height!=(int)y || frame->pixels[pixels-1]!=0x112233)
        fatal("VIDC failed to display the final VRAM pixel");
    drawscr();
    mem_write32(end-4,0xaabbcc);
    drawscr();
    if(frame->pixels[pixels-1]!=0xaabbcc)fatal("VIDC missed last-page update");
    /* An unchanged cursor must not cause another scaled host plot.
     * Its source bytes may change without touching any VRAM page. */
    cinit=0x10010000u;
    writevidc20(0x5000ffff);
    writevidc20(0x86000004);
    writevidc20(0x96000004);
    writevidc20(0x9700000c);
    mem_write32(cinit,1);
    drawscr();drawscr();
    unsigned count=updates;
    if(frame->pixels[x*4+4]!=0xffff)fatal("Missing test cursor");
    drawscr();
    if(updates!=count)fatal("Static cursor caused a redundant plot");
    mem_write32(cinit,4);
    drawscr();
    if(updates!=count+1 || frame->pixels[x*4+4] || frame->pixels[x*4+5]!=0xffff)
        fatal("Missed in-place cursor change");
    writevidc20(0x86000008);drawscr();
    if(frame->pixels[x*4+5] || frame->pixels[x*4+9]!=0xffff)fatal("Cursor failed to move");
    writevidc20(0x50ff0088);drawscr();
    if(frame->pixels[x*4+9]!=0xff0088)fatal("Missed cursor palette change");
    writevidc20(0x97000004);drawscr();
    if(frame->pixels[x*4+9])fatal("Stale cursor");
    writevidc20(0x100000cc);writevidc20(0x00000077);
    drawscr();
    if(frame->pixels[pixels-1]!=0xaabb77)fatal("Nonlinear 32-bit palette");
    if(vidc_using_neon()){
        if(!vidc_neon_runs)fatal("No vector copies");
        unsigned before=vidc_neon_runs;
        writevidc20(0x100000cc);writevidc20(0x00cccccc);
        vidc_set_neon(0);
        mem_write32(end-4,0xffaabbcc);drawscr();
        if(frame->pixels[pixels-1]!=0xaabbcc || vidc_neon_runs!=before)fatal("Scalar restore");
        if(!vidc_set_neon(1))fatal("NEON re-enable");
        mem_write32(end-4,0xfe123456);drawscr();
        if(frame->pixels[pixels-1]!=0x123456 || vidc_neon_runs<=before)fatal("NEON restart");
        puts("PASS NEON scanout, palette fallback, scalar restore and restart");
    }else if(vidc_neon_runs)fatal("NEON used without selection");
    /* A hidden VRAM write must not repaint a solid border. */
    iomd.vidcr=0;
    writevidc20(0x40112233);drawscr();
    unsigned border_updates=updates;
    uint32_t border_hash=frame_hash();
    dirtybuffer[0]=1;drawscr();
    if(updates!=border_updates || frame_hash()!=border_hash)fatal("Hidden VRAM repaint");
    writevidc20(0x40445566);drawscr();
    if(updates!=border_updates+1 || frame_hash()==border_hash)fatal("Stale border colour");
    resetbuffer();drawscr();
    if(updates!=border_updates+2)fatal("Missing border reset");
    iomd.vidcr=0x20;drawscr();
    if(updates!=border_updates+3)fatal("Missing DMA restart");
    puts("PASS border, hidden VRAM write, reset and DMA restart");
    printf("Scanout OK %ux%u 32bpp\n",x,y);
}

/* Every pixel of a random picture in 4, 8, 16 and 32 bpp, with and without
 * vector code, against the palette rules applied one pixel at a time. */
static void test_depths(void) {
    static const int kinds[]={2,3,4,6};
    enum { X=640,Y=480 };
    uint32_t base=0x02000000,pal[256];
    int vectors=vidc_using_neon();
    writevidc20(0x83000000);writevidc20(0x84000000|X);
    writevidc20(0x93000000);writevidc20(0x94000000|Y);
    iomd.vidinit=iomd.vidstart=base;
    iomd.vidend=base+2*1048576-2048;
    iomd.vidcr=0x20;
    uint32_t seed=1;
    for(uint32_t i=0;i<X*Y;i++){
        seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
        mem_write32(base+4*i,seed);
    }
    for(unsigned k=0;k<4;k++)for(int kind=0;kind<4;kind++){
        writevidc20(0xe0000000|kinds[k]<<5);
        writevidc20(0x10000000);
        /* Straight, 5 bits expanded to 8, a gamma that still depends on
         * those 5 bits, and one with no pattern at all. */
        for(unsigned i=0;i<256;i++){
            unsigned r=i&31,g=i>>1&31,b=i>>2&31;
            uint32_t v=i*0x010101u;
            if(kind==1)v=(r<<3|r>>2)|(g<<3|g>>2)<<8|(b<<3|b>>2)<<16;
            if(kind==2)v=(r*r/4)|(255-g*7)<<8|(b*37&255)<<16;
            if(kind==3){seed=seed*1103515245u+12345u;v=seed>>8;}
            writevidc20(v);
            pal[i]=v;
        }
        for(int pass=0;pass<=vectors;pass++){
            if(vectors)vidc_set_neon(pass);
            unsigned before=vidc_neon_runs;
            resetbuffer();drawscr();
            if(!frame || width!=X || height!=Y)fatal("Depth %d size %dx%d",kinds[k],width,height);
            for(uint32_t i=0;i<X*Y;i++){
                uint32_t want;
                if(kinds[k]==2)want=pal[mem_phys_read32(base+(i>>3)*4)>>(i&7)*4&15];
                else if(kinds[k]==3)want=pal[mem_phys_read32(base+(i>>2)*4)>>(i&3)*8&255];
                else if(kinds[k]==4){
                    unsigned v=mem_phys_read32(base+(i>>1)*4)>>(i&1)*16&0xffff;
                    want=(pal[v&255]&0xff)|(pal[v>>4&255]&0xff00)|(pal[v>>8]&0xff0000);
                }else{
                    uint32_t v=mem_phys_read32(base+i*4);
                    want=(pal[v&255]&0xff)|(pal[v>>8&255]&0xff00)|(pal[v>>16&255]&0xff0000);
                }
                if(frame->pixels[i]!=want)
                    fatal("Depth %d palette %d vectors %d pixel %u is %06x, not %06x",kinds[k],kind,pass,
                          (unsigned)i,(unsigned)frame->pixels[i],(unsigned)want);
            }
            int expect=pass && ((kinds[k]==4 && kind && kind<3) || (kinds[k]==6 && !kind));
            if((vidc_neon_runs!=before)!=expect)fatal("Depth %d palette %d vectors %d",kinds[k],kind,pass);
        }
    }
    printf("PASS 4, 8, 16 and 32 bpp pixels%s\n",vectors?", scalar and NEON":"");
}

/* Before the first guest instruction the MMU is off. Check the end
 * of every 2 MB bank and the first mirror of the selected aperture. */
static void test_vram(unsigned mb) {
    const uint32_t base=0x02000000, bank=0x200000;
    if(mem_vrammask!=mb*1048576u-1)fatal("Wrong VRAM mask");
    memset(dirtybuffer,0,mb*256);
    for(unsigned i=1;i<=mb/2;i++)
        mem_write32(base+i*bank-4,0xac000000+i);
    for(unsigned i=1;i<=mb/2;i++)
        if(mem_phys_read32(base+i*bank-4)!=0xac000000+i || !dirtybuffer[i*512-1])
            fatal("VRAM bank %u lost or not dirty",i);
    mem_write8(base+mb*1048576u,0x5a);
    if(mem_read8(base)!=0x5a)fatal("VRAM mirror missing");
    printf("VRAM OK %u MB\n",mb);
}

/* Write one distinct word at the end of every 4 KiB page, then
 * verify the inlined, physical and DMA paths, including both halves of
 * the second SIMM. Only run with a synthetic ROM before starting the CPU. */
static void test_ram(void) {
    if(config.mem_size!=256 || !ram1)fatal("Expected a second SIMM");
    for(uint32_t a=0x10000ffc;a<0x20000000;a+=4096)
        mem_write32(a,a^0x53a1700f);
    for(uint32_t a=0x10000ffc;a<0x20000000;a+=4096){
        uint32_t mask,v=a^0x53a1700f;
        const uint32_t *bank=mem_dma_region(a,&mask);
        if(!bank || bank[(a&mask)>>2]!=v || mem_read32(a)!=v || mem_phys_read32(a)!=v)
            fatal("RAM alias or lost write at %08x",a);
    }
    mem_write8(0x1fffffff,0x71);
    if(mem_read8(0x1fffffff)!=0x71 || mem_read8(0x1bffffff)==0x71)
        fatal("Second SIMM byte mapping");
    resetrpc();
    for(uint32_t a=0x10000ffc;a<0x20000000;a+=4096)
        if(mem_read32(a))fatal("RAM reset failed at %08x",a);
    config.mem_size=128;
    resetrpc();
    if(ram1 || mem_guest_ram(0x18000000))fatal("Second SIMM still mapped");
    config.mem_size=256;
    resetrpc();
    if(!ram1 || mem_read32(0x1ffffffc))fatal("Second SIMM remapping failed");
    puts("PASS RAM 256 MB, 65536 pages, DMA, reset, release and remap");
}

static void command(unsigned sector,unsigned command) {
    writeide(0x1f6,0xa0);writeide(0x1f2,1);writeide(0x1f3,sector);
    writeide(0x1f4,0);writeide(0x1f5,0);writeide(0x1f7,command);
    if(command==0x30 || command==0x50)
        for(int i=0;i<256;i++)writeidew(0xabcd);
    idecallback=0;callbackide();
}
static void range_read(unsigned drive,unsigned index,unsigned count) {
    writeide(0x1f6,drive);writeide(0x1f2,count);writeide(0x1f3,index&255);
    writeide(0x1f4,(index>>8)&255);writeide(0x1f5,(index>>16)&255);
    writeide(0x1f7,0x20);idecallback=0;callbackide();
}
static void sector(unsigned index) {
    if(!(readide(0x1f7)&8))fatal("Missing data sector %u",index);
    for(unsigned i=0;i<256;i++) {
        unsigned v=readidew();
        if(i<32 && v!=index)fatal("Sector %u gave %u",index,v);
    }
}
static void test_geometry(void) {
    command(1,0xec);
    if(!(readide(0x1f7)&8))fatal("No IDENTIFY data");
    unsigned id[256];
    for(unsigned i=0;i<256;i++)id[i]=readidew();
    if(id[3]!=2 || id[6]!=4 || !(id[49]&512) || id[60]!=260 || id[61])
        fatal("Wrong geometry");
    range_read(0xa0,4,2);sector(3);sector(4);
    range_read(0xa1,4,2);sector(7);sector(8);
    range_read(0xe0,4,0);
    for(unsigned i=4;i<260;i++)sector(i);
    if(readide(0x1f7)&8)fatal("Count 0 must end after 256 sectors");
    range_read(0xe0,259,2);sector(259);
    if(!(readide(0x1f7)&1))fatal("Read beyond image");
    range_read(0xa0,0,1);
    if(!(readide(0x1f7)&1))fatal("Invalid CHS sector zero");
    range_read(0xa2,1,1);
    if(!(readide(0x1f7)&1))fatal("Invalid CHS head");
    range_read(0xe0,0,1);sector(0);
    extern unsigned image_read_calls;
    printf("Geometry OK host_read_calls=%u\n",image_read_calls);
}
static void test_ide(void) {
    writeide(0x3f6,4);writeide(0x3f6,0);idecallback=0;callbackide();
    if(readide(0x1f1)!=1 || readide(0x1f2)!=1 || readide(0x1f3)!=1)
        fatal("ATA reset signature missing");
    writeide(0x1f6,0xb0);
    if(readide(0x1f2) || readide(0x1f3))fatal("Spurious slave");
    writeide(0x1f6,0xa0);
    writeide(0x1f1,3);writeide(0x1f2,8);writeide(0x1f7,0xef);
    idecallback=0;callbackide();
    if(readide(0x1f7)&1)fatal("PIO mode 0 rejected");
    command(1,0xef);if(!(readide(0x1f7)&1))fatal("Unexpected SET FEATURES accepted");
    command(1,0x7e);if(!(readide(0x1f7)&1))fatal("Unknown ATA command accepted");
    command(1,0x20);
    if(!(readide(0x1f7)&8))fatal("Sector read not ready");
    for(unsigned i=0;i<256;i++)
        if(readidew()!=((i*2&255)|((i*2+1)&255)<<8))fatal("Sector mismatch");
    command(17,0x20);if(!(readide(0x1f7)&1))fatal("EOF accepted");
    command(1,0x30);if(!(readide(0x1f7)&1))fatal("Write accepted");
    command(1,0x50);if(!(readide(0x1f7)&1))fatal("Format accepted");
    command(1,0xa0);if(!(readide(0x1f7)&1))fatal("ATA packet accepted");
    puts("IDE OK");
}
#ifdef __riscos__
#include <unixlib/local.h>
int __riscosify_control = __RISCOSIFY_NO_PROCESS;
#endif

void trace_line(const char *s) { fputs(s,stdout); }
void report_error(const char *s) { fprintf(stderr,"%s\n",s); }
/* Invoke the optional guest RPCScan diagnostic, then exercise the
 * physical set-2 make and break path without using host input. */
static void scan_input(uint64_t slots) {
    unsigned char state[128]={0};
    static const unsigned char keys[]={51,55,82,81,82,65,85,73};
    static const unsigned char moves[]={25,121,57,41,47,89,105,62,63,78,61,73};
    if(slots<540000000 || slots%2000000)return;
    if(slots==540000000)state[29]=1;
    if(slots>=560000000 && slots<592000000 && slots%4000000==0)
        state[keys[(slots-560000000)/4000000]]=1;
    if(slots>=640000000 && slots<760000000){
         static const unsigned wimp[]={0x18c,0x18d,0x18f,0x18e,8,127,0x18b,30,0,0,0x1cd,0};
         unsigned i=(slots-640000000)/10000000;
         if(wimp[i] && !(slots%10000000)){
             deliver_keys(wimp[i],state,slots);
             return;
         }
         if(!wimp[i] && slots%10000000<4000000)state[moves[i]]=1;
     }
    deliver_keys(0,state,slots);
}
int main(int argc,char **argv) {
    unsigned batches=argc>2?strtoul(argv[2],NULL,10):100;
    if(argc<2 || !batches || batches>10000) {
        puts("Probe ROM [million_slots [image|- [model0to2 [ramMB [test|- [vramMB]]]]]]");
        return 2;
    }
    int six=argc>6 && !strcmp(argv[6],"six");
    int adjust=six || (argc>6 && !strcmp(argv[6],"adjust"));
    int shutdown402=argc>6 && !strcmp(argv[6],"shutdown402");
    int early=shutdown402 || (argc>6 && !strcmp(argv[6],"desktop402"));
    int desktop_fs=argc>6 && (early || !strcmp(argv[6],"desktopfs") || adjust);
    int netcli=argc>6 && !strcmp(argv[6],"netcli");
    hostfs_skip=!netcli && (argc<=6 || (!desktop_fs && strcmp(argv[6],"host") && strcmp(argv[6],"scan")));
#ifdef ACCESS_LOOP_TEST
    if(netcli){
        net_share=1;
        strcpy(net_peer,getenv("TEST_PAIR")?"100.64.0.3":"127.0.0.2");
    }
#endif
    if(netcli || (argc>6 && !strcmp(argv[6],"net")))config.network_type=NetworkType_NAT;
    start_machine(argv[1],argc>3 && strcmp(argv[3],"-")?argv[3]:NULL,
        argc>5?atoi(argv[5]):32, argc>4?atoi(argv[4]):2,30,argc>7?(!strcmp(argv[7],"8")?8:!strcmp(argv[7],"2")?2:0):2);
    if(argc>6 && !strcmp(argv[6],"loops")){
        extern int loop_test(void);
        return loop_test();
    }
    if(argc>6 && !strcmp(argv[6],"idlecheck")){
        config.cpu_idle=1;
        run_quantum();
        if(!idle_wait || idle_calls!=1 || idle_blocks!=9 || arm.reg[0] ||
           arm.reg[1]!=16 || executed!=2000)fatal("Idle entry failed");
        run_quantum();
        if(!idle_wait || idle_blocks!=19 || arm.reg[0] || executed!=4000)
            fatal("Idle device tick failed");
        arm.event|=1;
        run_quantum();
        if(idle_wait || !arm.reg[0] || executed!=6000)fatal("IRQ wake failed");
        arm.event=0;rpcemu_idle();config.cpu_idle=0;
        run_quantum();
        if(idle_wait || executed!=8000)fatal("Idle cancel failed");
        puts("PASS Portable_Idle entry, time, IRQ wake, cancel");
        return 0;
    }
    if(argc>6 && !strcmp(argv[6],"ramcheck")){test_ram();return 0;}
    if(argc>6 && !strcmp(argv[6],"banks"))test_vram(config.vram_size);
    if(argc>6 && !strcmp(argv[6],"neonscan")){if(!vidc_set_neon(1))fatal("NEON unavailable");test_scanout(config.vram_size);test_depths();return 0;}
    if(argc>6 && !strcmp(argv[6],"scanout")){test_scanout(config.vram_size);test_depths();return 0;}
    /* The whole ROM through Native trial. Compare the checkpoints with a run
     * that has no test name: they must be the same. */
    if(argc>6 && !strcmp(argv[6],"native")){extern int native_enabled;native_enabled=1;}
    if(argc>6 && !strcmp(argv[6],"ide"))test_ide();
    if(argc>6 && !strcmp(argv[6],"geometry"))test_geometry();
    clock_t begin=clock();
    for(unsigned i=1;i<=batches;i++) {
        if(argc>6 && !strcmp(argv[6],"input"))trial_input(executed,0);
        if(argc>6 && !strcmp(argv[6],"disc"))trial_input(executed,1);
        if(shutdown402 && executed>=540000000 && executed<615000000)scan_input(executed);
        else if(netcli){
            if(executed<615000000)scan_input(executed);
#ifdef ACCESS_PAIR_TEST
            if(getenv("TEST_CLIENT") && executed>=860000000 && executed<915000000)
                scan_input(executed-300000000);
#endif
        }
        else if(argc>6 && !strcmp(argv[6],"scan"))scan_input(executed);
        else if(!hostfs_skip && !desktop_fs)host_input(executed);
        /* Test key make/break at the star prompt. Opt-in only. */
        if(six && (i==440 || i==442)){
            uint8_t space[]={0x29,0}; /* Acknowledge the missing boot drive. */
            if(i==440)keyboard_key_press(space);else keyboard_key_release(space);
        }
        unsigned exit_at=six?470:320;
        if(adjust && (i==exit_at || i==exit_at+2)){
            uint8_t x[]={0x22,0}; /* X selects Exit to desktop on Adjust */
            if(i==exit_at)keyboard_key_press(x);else keyboard_key_release(x);
        }
        unsigned start=early?200:500;
        if(!adjust && argc>6 && (desktop_fs || !strcmp(argv[6],"desktop")) && i>=start && i<start+32) {
            static const uint8_t keys[]={0x23,0x24,0x1b,0x42,0x2c,0x44,0x4d,0x5a};
            uint8_t scan[]={keys[(i-start)/4],0};
            if(i%4==0) keyboard_key_press(scan);
            if(i%4==2) keyboard_key_release(scan);
        }
        for(unsigned j=0;j<100;j++) run_slice();
        if(i==1 || i%25==0 || i==batches) {
            char s[160];describe(s,sizeof s);
            printf("%s hash=%08lx r0=%08lx\n",s,(unsigned long)frame_hash(),(unsigned long)arm.reg[0]);
            fflush(stdout);
        }
    }
    if(config.network_type==NetworkType_NAT){
        printf("NAT driver=%u tx=%u rx=%u drops=%u errors=%u\n",net_registered,net_tx,net_rx,net_drops,net_errors);
#ifdef ACCESS_LOOP_TEST
        printf("Access sent=%u received=%u dropped=%u status=%s\n",
          access_sent,access_received,access_dropped,access_status());
#endif
        net_close();
    }
    if(!hostfs_skip)printf("HostFS registered=%u calls=%u bytes=%u written=%u errors=%u\n",
        hostfs_registered,hostfs_calls,hostfs_read,hostfs_written,hostfs_errors);
#ifdef RPCEMU_NO_DEBUGGER
    extern unsigned loop_hits,loop_slots;
    printf("Decoded loop calls=%u slots=%u\n",loop_hits,loop_slots);
    extern unsigned native_slots,tr_blocks,tr_flushes,tr_dropped,tr_entries;
    printf("Native slots=%u blocks=%u entries=%u flushes=%u changed pages=%u\n",
        native_slots,tr_blocks,tr_entries,tr_flushes,tr_dropped);
#endif
    printf("CPU clock ticks %lu at %lu/s, frame allocations %u\n",
           (unsigned long)(clock()-begin),(unsigned long)CLOCKS_PER_SEC,allocations);
#ifndef __riscos__
    if(frame && getenv("DUMP_FRAME")) {
        FILE *f=fopen("build/last.ppm","wb");
        if(!f) return 3;
        fprintf(f,"P6\n%d %d\n255\n",width,height);
        for(int i=0;i<width*height;i++) fwrite(&frame->pixels[i],1,3,f);
        fclose(f);
    }
#endif
    return 0;
}
