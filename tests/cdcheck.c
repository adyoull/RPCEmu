/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "platform.h"
#include "ide.h"
#include "cdrom-iso.h"
#undef NDEBUG
#include <assert.h>

void trace_line(const char *s){(void)s;}
void report_error(const char *s){fatal("%s",s);}
static void pump(void){
    for(int i=0;idecallback && i<10;i++){idecallback=0;callbackide();}
    assert(!idecallback);
}
static unsigned command(int op){writeide(0x1f7,op);pump();return readide(0x1f7);}
static unsigned packet(unsigned op,unsigned lba,unsigned count,unsigned flags){
    unsigned char data[12]={op,0,lba>>24,lba>>16,lba>>8,lba,0,count>>8,count,flags,0,0};
    if(op==0x03 || op==0x12)data[4]=count;
    if(op==0x1b)data[4]=flags;
    assert(command(0xa0)&8);
    for(int i=0;i<12;i+=2)writeidew(data[i]|data[i+1]<<8);
    pump();return readide(0x1f7);
}
static unsigned char buf[2048];
static void read_data(int n){
    assert(n<=sizeof buf && (readide(0x1f7)&8));
    assert((readide(0x1f4)|(readide(0x1f5)<<8))==n);
    for(int i=0;i<n;i+=2){
        unsigned v=readidew();buf[i]=v;buf[i+1]=v>>8;
    }
    pump();
}
static void sense(int key,int asc){
    assert(packet(3,0,18,0)&8);
    read_data(18);
    assert(buf[0]==0x70 && buf[2]==key && buf[12]==asc);
}
int main(void){
    config.cdromenabled=1;
    assert(iso_open("one.iso") && iso_blocks()==32);
    iso_init();resetide();
    assert((command(0xec)&1) && readide(0x1f5)==0xeb);
    writeide(0x1f6,0xb0);
    assert(command(0xec)&1);
    assert(readide(0x1f6)&16);
    assert(command(0xa1)&8);
    assert((readidew()&0x9f80)==0x8580);
    for(int i=1;i<256;i++)readidew();
    assert(!(command(0xef)&1));
    assert(packet(0x12,0,36,0)&8);read_data(36);
    assert(buf[0]==5 && (buf[1]&128));
    assert(packet(0x25,0,0,0)&8);read_data(8);
    assert(buf[3]==31 && buf[6]==8);
    assert(packet(0x28,20,2,0)&8 && !ide_cd_idle());
    read_data(2048);read_data(2048);
    assert(!memcmp(buf,"RPCEmu first CD",15) && ide_cd_idle());
    assert(!iso_open("bad.iso") && !iso_open("missing.iso") && iso_active());
    assert(packet(0xbe,31,2,0x10)&1);sense(5,0x21);sense(0,0);
    assert(packet(0xbe,1,1,0xff)&1);sense(5,0x24);
    assert(iso_open("two.iso"));
    assert(packet(0,0,0,0)&1);sense(6,0x28);
    assert(packet(0xbe,21,1,0x10)&8);read_data(2048);
    assert(!memcmp(buf,"RPCEmu second CD",16));
    assert(!(packet(0x1b,0,0,2)&1) && !iso_active());
    assert(packet(0,0,0,0)&1);sense(6,0x28);
    assert(packet(0,0,0,0)&1);sense(2,0x3a);
    iso_close();config.cdromenabled=0;resetide();
    writeide(0x1f6,0xb0);assert(command(0xa1)==0);
    puts("PASS ISO detection, range checks, ATAPI read, replacement, eject and sense");
    return 0;
}
