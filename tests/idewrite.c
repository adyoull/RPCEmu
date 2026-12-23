/* SPDX-License-Identifier: GPL-2.0-or-later
 * Exercise actual ATA data ports on a private fixed-size image. */
#include "platform.h"
#include "ide.h"
#include <unistd.h>
#include <sys/file.h>
#undef NDEBUG
#include <assert.h>
void trace_line(const char *s){(void)s;}
void report_error(const char *s){fatal("%s",s);}
static unsigned char expected[261*512],actual[sizeof expected];
static void begin(int drive,int index,int count){
    writeide(0x1f6,drive);
    writeide(0x1f2,count);
    writeide(0x1f3,index);
    writeide(0x1f4,index>>8);
    writeide(0x1f5,index>>16);
    writeide(0x1f7,0x30);
}
static void data(int sector,int bytes){
    assert((readide(0x1f7)&0x49)==0x48);
    for(int i=0;i<256;i++){
        int v=(sector*511+i)&65535;
        expected[sector*512+i*2]=v;
        expected[sector*512+i*2+1]=v>>8;
        if(bytes){writeide(0x1f0,v);writeide(0x1f0,v>>8);}
        else writeidew(v);
    }
    if(bytes){idecallback=0;callbackide();}
}
static void compare(const char *path,int n){
    FILE *f=fopen(path,"rb");
    assert(f && fread(actual,1,n,f)==n && fgetc(f)==EOF && !ferror(f));
    assert(!fclose(f) && !memcmp(expected,actual,n));
}
int main(int argc,char **argv){
    assert(argc==2);
    start_machine(argv[1],NULL,16,2,30,2);
    for(int skip=0;skip<2;skip++){
        char path[]="imageXXXXXX";
        int fd=mkstemp(path), n=(260+skip)*512;
        memset(expected,0x5a,n);
        memcpy(expected+skip*512+0xdc0,"\011\004\002",3);
        assert(fd>=0 && write(fd,expected,n)==n);
        assert(!flock(fd,LOCK_EX) && !ide_open_image(path,1));
        close(fd);
        assert(ide_open_image(path,1));
        resetide();
        begin(0xe0,259,2);assert(readide(0x1f7)&1);
        begin(0xa0,0,1);assert(readide(0x1f7)&1);
        begin(0xa2,1,1);assert(readide(0x1f7)&1);
        begin(0xe0,256,1);
        for(int j=0;j<255;j++)writeidew(0);
        resetide();writeidew(0);
        compare(path,n);
        begin(0xa1,4,2);data(7+skip,0);data(8+skip,0);
        assert(readide(0x1f7)==0x40 && !readide(0x1f2));
        writeidew(0x4321);
        compare(path,n);
        begin(0xe0,0,1);data(skip,1);
        begin(0xe0,4,0);
        for(int j=4;j<260;j++)data(j+skip,0);
        assert(readide(0x1f7)==0x40 && !readide(0x1f2));
        writeide(0x1f7,0xe7);idecallback=0;callbackide();
        assert(readide(0x1f7)==0x40);
        compare(path,n);
        ide_close_image();
        assert(ide_open_image(path,0));
        resetide();
        begin(0xe0,1,1);assert(readide(0x1f7)&1);
        for(int i=0;i<256;i++)writeidew(0);
        ide_close_image();
        compare(path,n);
        assert(!unlink(path));
    }
    puts("PASS ADFS image writes, CHS, LBA, 256 sectors, offsets, bounds, reset, lock, flush and read-only");
    return 0;
}
