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

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <strings.h>
#include "hostfs.h"
#include "share.h"
#include "modules.h"
#include "rpcemu.h"
#include "podules.h"
#include "podulerom.h"

#define MAXROMS 16
#define CAPACITY (4u*1024u*1024u)
#include "profile.h"
static unsigned count;
static uint32_t titles[MAXROMS];

static uint8_t *podulerom = NULL;
static uint32_t poduleromsize = 0;
static uint32_t chunkbase;
static uint32_t filebase;

static const char description[] = "RPCEmu Support";

// Variables for Support Podule functions (currently Scroll Wheel)
static podule *self = NULL;
static uint8_t message[2];
static int enable = 0;

/**
 *
 *
 * @param type
 * @param filebase
 * @param size
 */
static void
makechunk(uint8_t type, uint32_t filebase, uint32_t size)
{
	podulerom[chunkbase++] = type;
	podulerom[chunkbase++] = (uint8_t) size;
	podulerom[chunkbase++] = (uint8_t) (size >> 8);
	podulerom[chunkbase++] = (uint8_t) (size >> 16);

	podulerom[chunkbase++] = (uint8_t) filebase;
	podulerom[chunkbase++] = (uint8_t) (filebase >> 8);
	podulerom[chunkbase++] = (uint8_t) (filebase >> 16);
	podulerom[chunkbase++] = (uint8_t) (filebase >> 24);
}

/**
 * Podule byte write function for podulerom
 *
 * @param p       podule pointer (unused)
 * @param io_type Write to IOC, MEMC or EASI space
 * @param addr    Address of byte to write
 * @param val     Value of byte
 */
static void
podulerom_write8(podule *p, PoduleIoType io_type, uint32_t addr, uint8_t val)
{
	NOT_USED(p);

	if (io_type == PODULE_IO_TYPE_IOC) {
		switch (addr & 0x3ffc) {
		case 0: // Interrupt clear
			podule_irq_lower(p);
			break;
		case 4: // Enable
			enable = (val != 0);
			break;
		}
	}
}

/**
 * Podule byte read function for podulerom
 *
 * @param p       podule pointer (unused)
 * @param io_type Read from IOC, MEMC or EASI space
 * @param addr    Address of byte to read
 * @return Contents of byte
 */
static uint8_t
podulerom_read8(podule *p, PoduleIoType io_type, uint32_t addr)
{
	NOT_USED(p);

	if (io_type == PODULE_IO_TYPE_EASI && (poduleromsize > 0)) {
		addr = (addr & 0x00ffffff) >> 2;
		if (addr < poduleromsize) {
			return podulerom[addr];
		}
		return 0x00;
	} else if (io_type == PODULE_IO_TYPE_IOC) {
		switch (addr & 0x3ffc) {
		case 0: // Interrupt status
			return 0xfa | (p->irq ? 1 : 0);
		case 4: // Message (low)
			return message[0];
		case 8: // Message (high)
			return message[1];
		default:
			return 0;
		}
	}
	return 0xff;
}

/**
 * Add the ROM Podule to the list of active podules.
 *
 * Called on emulated machine reset
 */
void
podulerom_reset(void)
{
	self = NULL;
	if (!poduleromsize) return;
	self = addpodule(NULL, NULL, podulerom_write8,
	                 NULL, NULL, podulerom_read8,
	                 NULL, NULL);

	enable = 0;
	memset(message, 0, sizeof(message));
}


/* Native adaptation. Leave room for the description, all module entries
 * and a terminating zero chunk, even when the list is full. */
static uint32_t word(const uint8_t *p)
{
    return p[0] | p[1]<<8 | p[2]<<16 | (uint32_t)p[3]<<24;
}

static void install(const char *name, const uint8_t *bytes, uint32_t n)
{
    if (count == MAXROMS || n < 24 || n > CAPACITY-filebase)
        fatal("Invalid size or podule full adding %s",name);
    uint32_t title=word(bytes+16);
    if (title<24 || title>=n || bytes[title]<33 || !memchr(bytes+title,0,n-title))
        fatal("Missing module title in %s",name);
    for(unsigned i=0;i<4;i++){
        uint32_t addr=word(bytes+4*i);
        if((addr&3) || addr>n-4) fatal("Invalid module entry in %s",name);
    }
    for(unsigned i=0;i<count;i++)
        if(!strcasecmp((char *)podulerom+titles[i],(const char *)bytes+title))
            fatal("Duplicate podule module in %s",name);
    titles[count++]=filebase+title;
    if(bytes!=podulerom+filebase) memcpy(podulerom+filebase,bytes,n);
    makechunk(0x81,filebase,n);
    filebase+=(n+3u)&~3u;
    rpclog("Podule module %u %s (%u bytes)\n",count,name,(unsigned)n);
}
/* The built-in modules are kept one byte per element (see embed.py).
 * Unpack each into the card, then check and register it there. */
static void install_builtin(const char *name, const uint16_t *halves, uint32_t n)
{
    if (n > CAPACITY-filebase)
        fatal("Invalid size or podule full adding %s",name);
    module_bytes(podulerom+filebase,halves,n);
    install(name,podulerom+filebase,n);
}

void closepodulerom(void)
{
    free(podulerom);
    podulerom=NULL;
    count=poduleromsize=0;
    self=NULL;
    enable=0;
    memset(message,0,sizeof message);
}
void initpodulerom(void)
{
    closepodulerom();
    if(hostfs_skip) return;
    FILE *order=fopen(profile.order,"rb");
    if(!hostfs_enabled && !order) return;
    podulerom=calloc(CAPACITY,1);
    if(!podulerom) fatal("No memory for support podule");
    chunkbase=16;
    filebase=16+8*(MAXROMS+2);
    podulerom[1]=3;
    podulerom[12]=1;
    memcpy(podulerom+filebase,description,sizeof description);
    makechunk(0xf5,filebase,sizeof description);
    filebase+=(sizeof description+3u)&~3u;
    if(hostfs_enabled){
        install_builtin("HostFS",mod_hostfs,MODULE_SIZE(mod_hostfs));
        /* Only the Filer presentation changes. The Shared path stays online. */
        if(shared_icon)
            install_builtin("HostFSFiler",mod_hostfsfiler,MODULE_SIZE(mod_hostfsfiler));
        else
            install_builtin("HostFSFiler",mod_hostfsprivate,MODULE_SIZE(mod_hostfsprivate));
    }
    if(order){
        char name[128],path[192];
        while(fgets(name,sizeof name,order)){
            name[strcspn(name,"\r\n")]=0;
            if(!*name || *name=='#') continue;
            if(strlen(name)>64 || strspn(name,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_!-")!=strlen(name))
                fatal("Invalid leaf name in Modules.Order");
            snprintf(path,sizeof path,"%s%s",profile.modules,name);
            FILE *f=fopen(path,"rb");
            if(!f) fatal("Cannot read podule module %s",name);
            size_t n=fread(podulerom+filebase,1,CAPACITY-filebase,f);
            if(ferror(f) || fgetc(f)!=EOF) fatal("Cannot fit podule module %s",name);
            fclose(f);
            install(name,podulerom+filebase,n);
        }
        if(ferror(order)) fatal("Cannot read Modules.Order");
        fclose(order);
    }
    if(count) poduleromsize=filebase;
    else {free(podulerom); podulerom=NULL;}
}

/**
 * Fill in mouse wheel message and generate IRQ (if enabled).
 *
 * Called with mouse wheel change from GUI.
 *
 * @param dy Change in mouse wheel
 */
void
podulerom_mouse_wheel_change(int dy)
{
	if (self == NULL || !enable) {
		// Unavailable or inactive
		return;
	}

	// Fill in message details
	if (dy > 0) {
		message[0] = 1;
		message[1] = 1;
	} else if (dy < 0) {
		message[0] = 1;
		message[1] = 0xff;
	} else {
		message[0] = 0;
	}

	// Generate IRQ
	podule_irq_raise(self);
}
