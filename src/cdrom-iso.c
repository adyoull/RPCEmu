/*
  RPCEmu - An Acorn system emulator

  Copyright (C) 2005-2010 Sarah Walker

  This program is free software; you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation; either version 2 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program; if not, write to the Free Software
  Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */

#define _LARGEFILE_SOURCE
#define _LARGEFILE64_SOURCE
#include <stdio.h>
#include <string.h>
#include "rpcemu.h"
#include "ide.h"
#include "cdrom-iso.h"

/* Read-only ISO data CDs. The previous medium stays mounted if opening or
 * validating a replacement fails. No file operations on an MWC worker. */
static ATAPI iso_atapi;
static FILE *iso_file;
static unsigned sectors;
static int changed;

unsigned iso_blocks(void){return sectors;}
int iso_active(void){return iso_file!=NULL;}
static int iso_ready(void){
    if(changed){changed=0;atapi_discchanged();return 0;}
    return iso_active();
}
int iso_sector(uint8_t *b,unsigned sector){
    if(!iso_file || sector>=sectors || fseeko64(iso_file,(off64_t)sector*2048,SEEK_SET))return 0;
    return fread(b,1,2048,iso_file)==2048;
}
void iso_close(void){
    if(iso_file){fclose(iso_file);changed=1;}
    iso_file=NULL;sectors=0;
    config.isoname[0]=0;
}
int iso_open(const char *fn){
    atapi=&iso_atapi;
    if(!fn || !*fn){iso_close();return 1;}
    if(strlen(fn)>=sizeof config.isoname)return 0;
    FILE *f=fopen64(fn,"rb");
    if(!f)return 0;
    off64_t bytes=fseeko64(f,0,SEEK_END)?-1:ftello64(f);
    unsigned char descriptor[2048];
    int found=0;
    if(bytes>=18*2048 && !(bytes%2048) && bytes/2048<=0x7fffffff &&
       !fseeko64(f,16*2048,SEEK_SET)){
        for(int i=0;i<64 && fread(descriptor,1,2048,f)==2048;i++){
            const unsigned char *p=descriptor;
            if(memcmp(p+1,"CD001",5) || p[6]!=1 || p[0]==255)break;
            if(p[0]!=1)continue;
            unsigned extent=p[80]|p[81]<<8|p[82]<<16|(unsigned)p[83]<<24;
            found=p[128]==0 && p[129]==8 && extent>=18 && extent<=bytes/2048;
            break;
        }
    }
    if(!found){fclose(f);return 0;}
    if(iso_file)fclose(iso_file);
    iso_file=f;sectors=(unsigned)(bytes/2048);changed=1;
    memmove(config.isoname,fn,strlen(fn)+1);
    return 1;
}
void iso_init(void){
    atapi=&iso_atapi;
    if(iso_file)changed=0; /* Initial device discovery, not a disc swap. */
}

static int iso_readtoc(unsigned char *b, unsigned char starttrack, int msf)
{
        int len=4;
        if (!iso_file) return 0;
        unsigned blocks=sectors;
        if (starttrack <= 1) {
          b[len++] = 0; // Reserved
          b[len++] = 0x14; // ADR, control
          b[len++] = 1; // Track number
          b[len++] = 0; // Reserved

          // Start address
          if (msf) {
            b[len++] = 0; // reserved
            b[len++] = 0; // minute
            b[len++] = 2; // second
            b[len++] = 0; // frame
          } else {
            b[len++] = 0;
            b[len++] = 0;
            b[len++] = 0;
            b[len++] = 0; // logical sector 0
          }
        }

        b[2]=b[3]=1; /*First and last track numbers*/
        b[len++] = 0; // Reserved
        b[len++] = 0x16; // ADR, control
        b[len++] = 0xaa; // Track number
        b[len++] = 0; // Reserved

        if (msf) {
          b[len++] = 0; // reserved
          b[len++] = (uint8_t)(((blocks + 150) / 75) / 60); // minute
          b[len++] = (uint8_t)(((blocks + 150) / 75) % 60); // second
          b[len++] = (uint8_t)((blocks + 150) % 75); // frame;
        } else {
          b[len++] = (uint8_t)((blocks >> 24) & 0xff);
          b[len++] = (uint8_t)((blocks >> 16) & 0xff);
          b[len++] = (uint8_t)((blocks >> 8) & 0xff);
          b[len++] = (uint8_t)((blocks >> 0) & 0xff);
        }
        b[0] = (uint8_t)(((len-4) >> 8) & 0xff);
        b[1] = (uint8_t)((len-4) & 0xff);
        return len;
}

static ATAPI iso_atapi={
    .ready=iso_ready,.readtoc=iso_readtoc,.eject=iso_close,.exit=iso_close
};
