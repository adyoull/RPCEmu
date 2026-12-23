/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RPCEMU_VRAM402_H
#define RPCEMU_VRAM402_H
#include <stddef.h>
#include <stdint.h>

static uint32_t vram402_crc32(const uint8_t *p,size_t size) {
    uint32_t crc=0xffffffffu;
    while(size--){
        crc^=*p++;
        for(unsigned i=0;i<8;i++)
            crc=(crc>>1)^(0xedb88320u & (0u-(crc&1u)));
    }
    return ~crc;
}

/* This 4.02 kernel's bank probe recognises at most two megabytes.
 * Change only the successful 2 MB case (MOVEQ r6,#2) in guest memory.
 * Reject any other ROM, including modified builds with the same code. */
static int vram402_apply(uint32_t *image,size_t size,unsigned video_mb) {
    if(video_mb!=8 || size!=4194304 || image[0x14744/4]!=0xe3a00402u ||
       image[0x14750/4]!=0x03a06002u ||
       vram402_crc32((const uint8_t *)image,size)!=0xa761d9a3u) return 0;
    image[0x14750/4]=0x03a06008u;
    return 1;
}
#endif
