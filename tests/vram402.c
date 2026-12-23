/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include "vram402.h"

int main(void) {
    static uint32_t image[4194304/4];
    assert(vram402_crc32((const uint8_t *)"123456789",9)==0xcbf43926u);
    assert(!vram402_apply(image,sizeof image,8));
    image[0x14744/4]=0xe3a00402u;
    image[0x14750/4]=0x03a06002u;
    assert(!vram402_apply(image,sizeof image,2));
    assert(!vram402_apply(image,2097152,8));
    assert(!vram402_apply(image,sizeof image,8));
    assert(image[0x14750/4]==0x03a06002u);
    puts("PASS 4.02 VRAM image identification and rejection of lookalike firmware");
    return 0;
}
