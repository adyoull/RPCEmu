/* SPDX-License-Identifier: GPL-2.0-or-later
 * Streaming reader for a RISC OS !Squash ROM. SQSH has a 20-byte
 * header, followed by a block-mode Unix compress stream (12 bits).
 * Only the declared byte count is used, never the load / exec addresses.
 * https://www.riscos.com/support/developers/prm/fileformats.html */
#include <stdint.h>
#include <stdio.h>

static int squash_rom(FILE *file,uint8_t *out,unsigned size) {
    /* LZW codes are packed low bit first in groups of eight.
     * Width changes and CLEAR discard the rest of the current group. */
    uint16_t prefix[4096];
    uint8_t suffix[4096],stack[4096],group[12];
    unsigned width=9,next=257,prev=0,used=0,first=0;
    int have_prev=0;
    if(fgetc(file)!=0x1f || fgetc(file)!=0x9d || fgetc(file)!=0x8c)return 0;
    for(;;){
        size_t bytes=fread(group,1,width,file);
        if(!bytes)return !ferror(file) && used==size && have_prev;
        if(bytes<2 || used==size)return 0;
        unsigned count=bytes*8/width;
        for(unsigned i=0;i<count;i++){
            unsigned pos=i*width,off=pos>>3;
            unsigned word=group[off]|((unsigned)group[off+1]<<8);
            if(off+2<bytes)word|=(unsigned)group[off+2]<<16;
            unsigned code=(word>>(pos&7))&((1u<<width)-1);
            if(code==256){
                width=9;next=257;have_prev=0;
                break;
            }
            if(!have_prev && code>255)return 0;
            if(code>next || used>=size)return 0;
            unsigned top=0,k=code;
            if(code==next){
                stack[top++]=first;
                k=prev;
            }
            /* Each dictionary prefix is a strictly earlier entry. */
            while(k>=257){
                if(k>=next || top>=sizeof stack)return 0;
                stack[top++]=suffix[k];
                k=prefix[k];
            }
            if(k>255 || top>=size-used)return 0;
            first=k;
            out[used++]=first;
            while(top)out[used++]=stack[--top];
            if(have_prev && next<4096){
                prefix[next]=prev;suffix[next++]=first;
            }
            prev=code;have_prev=1;
            if(next==(1u<<width) && width<12){
                width++;
                break;
            }
        }
    }
}
