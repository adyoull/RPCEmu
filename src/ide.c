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

/* IDE emulation */

void callbackide(void);

#define _LARGEFILE_SOURCE
#define _LARGEFILE64_SOURCE
#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <sys/types.h>
#ifndef __riscos__
#include <sys/file.h>
#endif

#include "rpcemu.h"
#include "vidc20.h"
#include "mem.h"
#include "iomd.h"
#include "ide.h"
#include "cdrom-iso.h"
#include "arm.h"

/* Bits of 'atastat' */
#define ERR_STAT		0x01
#define DRQ_STAT		0x08 /* Data request */
#define READY_STAT		0x40
#define BUSY_STAT		0x80

/* Bits of 'error' */
#define ABRT_ERR		0x04 /* Command aborted */
#define MCR_ERR			0x08 /* Media change request */

/* ATA Commands */
#define WIN_SRST			0x08 /* ATAPI Device Reset */
#define WIN_RECAL			0x10
#define WIN_RESTORE			WIN_RECAL
#define WIN_READ			0x20 /* 28-Bit Read */
#define WIN_WRITE			0x30 /* 28-Bit Write */
#define WIN_VERIFY			0x40 /* 28-Bit Verify */
#define WIN_FLUSH 0xe7
#define WIN_FORMAT			0x50
#define WIN_SEEK			0x70
#define WIN_SPECIFY			0x91 /* Initialize Drive Parameters */
#define WIN_PACKETCMD			0xA0 /* Send a packet command. */
#define WIN_PIDENTIFY			0xA1 /* Identify ATAPI device */
#define WIN_SETFEATURES 0xEF
#define WIN_SETIDLE1			0xE3
#define WIN_IDENTIFY			0xEC /* Ask drive to identify itself */

/* ATAPI Commands */
#define GPCMD_INQUIRY			0x12
#define GPCMD_MODE_SELECT_10		0x55
#define GPCMD_MODE_SENSE_10		0x5a
#define GPCMD_PAUSE_RESUME		0x4b
#define GPCMD_PLAY_AUDIO_12		0xa5
#define GPCMD_READ_CD			0xbe
#define GPCMD_READ_HEADER		0x44
#define GPCMD_READ_SUBCHANNEL		0x42
#define GPCMD_READ_TOC_PMA_ATIP		0x43
#define GPCMD_REQUEST_SENSE		0x03
#define GPCMD_SEEK			0x2b
#define GPCMD_SEND_DVD_STRUCTURE	0xad
#define GPCMD_SET_SPEED			0xbb
#define GPCMD_START_STOP_UNIT		0x1b
#define GPCMD_TEST_UNIT_READY		0x00

/* Mode page codes for mode sense/set */
#define GPMODE_R_W_ERROR_PAGE		0x01
#define GPMODE_CDROM_PAGE		0x0d
#define GPMODE_CAPABILITIES_PAGE	0x2a
#define GPMODE_ALL_PAGES		0x3f

/* ATAPI Sense Keys */
#define SENSE_NONE		0
#define SENSE_NOT_READY		2
#define SENSE_ILLEGAL_REQUEST	5
#define SENSE_UNIT_ATTENTION	6

/* ATAPI Additional Sense Codes */
#define ASC_ILLEGAL_OPCODE		0x20
#define ASC_MEDIUM_NOT_PRESENT		0x3a

/* Tell RISC OS that we have a 4x CD-ROM drive (600kb/sec data, 706kb/sec raw).
   Not that it means anything */
#define CDROM_SPEED	706

/** Evaluate to non-zero if the currently selected drive is an ATAPI device */
#define IDE_DRIVE_IS_CDROM(ide) \
	(config.cdromenabled && (ide.drive == 1))

ATAPI *atapi;
int idecallback = 0;

static void callreadcd(void);
static void atapicommand(void);
static void packet_end(int error);

static struct
{
        uint8_t atastat;
        unsigned char error;
        int secount,sector,cylinder,head,drive,cylprecomp;
        unsigned char command;
        unsigned char fdisk;
        int pos;
        int packlen;
        int spt[2], hpc[2];
        int packetstatus;
        int cdpos,cdlen;
        unsigned char asc,sense_key;
        int discchanged;
        int reset;
        FILE *hdfile[2];
        int skip512[2];
        int lba_cmd[2];
        uint16_t buffer[65536];
} ide;

static inline void
ide_irq_raise(void)
{
	iomd.irqb.status |= IOMD_IRQB_IDE;
	updateirqs();
}

static inline void
ide_irq_lower(void)
{
	iomd.irqb.status &= ~IOMD_IRQB_IDE;
	updateirqs();
}

/**
 * Copy a string into a buffer, padding with spaces, and placing characters as
 * if they were packed into 16-bit values, stored little-endian.
 *
 * @param str Destination buffer
 * @param src Source string
 * @param len Length of destination buffer to fill in. Strings shorter than
 *            this length will be padded with spaces.
 */
static void
ide_padstr(char *str, const char *src, int len)
{
	int i, v;

	for (i = 0; i < len; i++) {
		if (*src != '\0') {
			v = *src++;
		} else {
			v = ' ';
		}
		str[i ^ 1] = v;
	}
}

/**
 * Copy a string into a buffer, padding with spaces. Does not add string
 * terminator.
 *
 * @param buf      Destination buffer
 * @param buf_size Size of destination buffer to fill in. Strings shorter than
 *                 this length will be padded with spaces.
 * @param src      Source string
 */
static void
ide_padstr8(uint8_t *buf, int buf_size, const char *src)
{
	int i;

	for (i = 0; i < buf_size; i++) {
		if (*src != '\0') {
			buf[i] = *src++;
		} else {
			buf[i] = ' ';
		}
	}
}

/**
 * Fill in ide.buffer with the output of the "IDENTIFY DEVICE" command
 */
static long extent;
static void
ide_identify(void)
{
	memset(ide.buffer, 0, 512);

    uint32_t count=(uint32_t)(extent/512)-ide.skip512[ide.drive];
    uint32_t heads=ide.hpc[ide.drive], sectors=ide.spt[ide.drive];
    uint32_t cylinders=count/(heads*sectors);
    ide.buffer[1]=cylinders>65535?65535:cylinders;
    ide.buffer[3]=heads;
    ide.buffer[6]=sectors;
    ide.buffer[49]=0x200;
    ide.buffer[60]=count&65535; ide.buffer[61]=count>>16;
	ide_padstr((char *) (ide.buffer + 10), "", 20); /* Serial Number */
	ide_padstr((char *) (ide.buffer + 23), "v1.0", 8); /* Firmware */
	ide_padstr((char *) (ide.buffer + 27), "RPCEmuHD", 40); /* Model */
	ide.buffer[50] = 0x4000; /* Capabilities */
}

/**
 * Fill in ide.buffer with the output of the "IDENTIFY PACKET DEVICE" command
 */
static void
ide_atapi_identify(void)
{
	memset(ide.buffer, 0, 512);

	ide.buffer[0] = 0x8000 | (5<<8) | 0x80; /* ATAPI device, CD-ROM drive, removable media */
	ide_padstr((char *) (ide.buffer + 10), "", 20); /* Serial Number */
	ide_padstr((char *) (ide.buffer + 23), "v1.0", 8); /* Firmware */
	ide_padstr((char *) (ide.buffer + 27), "RPCEmuCD", 40); /* Model */
	ide.buffer[49] = 0x200; /* LBA supported */
}

/**
 * Fill in ide.buffer with the output of the ATAPI "MODE SENSE" command
 *
 * @param pos Offset within the buffer to start filling in data
 *
 * @return Offset within the buffer after the end of the data
 */
static uint32_t
ide_atapi_mode_sense(uint32_t pos)
{
	uint8_t *buf = (uint8_t *) ide.buffer;

	/* &01 - Read error recovery */
	buf[pos++] = GPMODE_R_W_ERROR_PAGE;
	buf[pos++] = 6; /* Page length */
	buf[pos++] = 0; /* Error recovery parameters */
	buf[pos++] = 3; /* Read retry count */
	buf[pos++] = 0; /* Reserved */
	buf[pos++] = 0; /* Reserved */
	buf[pos++] = 0; /* Reserved */
	buf[pos++] = 0; /* Reserved */

	/* &0D - CD-ROM Parameters */
	buf[pos++] = GPMODE_CDROM_PAGE;
	buf[pos++] = 6; /* Page length */
	buf[pos++] = 0; /* Reserved */
	buf[pos++] = 1; /* Inactivity time multiplier *NEEDED BY RISCOS* value is a guess */
	buf[pos++] = 0; buf[pos++] = 60; /* MSF settings */
	buf[pos++] = 0; buf[pos++] = 75; /* MSF settings */

	/* &2A - CD-ROM capabilities and mechanical status */
	buf[pos++] = GPMODE_CAPABILITIES_PAGE;
	buf[pos++] = 0x12; /* Page length */
	buf[pos++] = 0; buf[pos++] = 0; /* CD-R methods */
	buf[pos++] = 0; /* Data-only ISO drive */
	buf[pos++] = 0; /* Some other stuff not supported */
	buf[pos++] = 0; /* Some other stuff not supported (lock state + eject) */
	buf[pos++] = 0; /* Some other stuff not supported */
	buf[pos++] = (uint8_t) (CDROM_SPEED >> 8);
	buf[pos++] = (uint8_t) CDROM_SPEED; /* Maximum speed */
	buf[pos++] = 0; buf[pos++] = 2; /* Number of audio levels - on and off only */
	buf[pos++] = 0; buf[pos++] = 0; /* Buffer size - none */
	buf[pos++] = (uint8_t) (CDROM_SPEED >> 8);
	buf[pos++] = (uint8_t) CDROM_SPEED; /* Current speed */
	buf[pos++] = 0; /* Reserved */
	buf[pos++] = 0; /* Drive digital format */
	buf[pos++] = 0; /* Reserved */
	buf[pos++] = 0; /* Reserved */

	return pos;
}

/**
 * Return the sector offset for the current register values
 */
static int64_t
ide_get_sector(void)
{
	if (ide.lba_cmd[ide.drive]) {
		// LBA Addressing
		// from ATA-3 head is bits 27:24, cyl is 23:8, sec is 7:0
		return ide.skip512[ide.drive] + (int64_t) ((ide.head << 24) | (ide.cylinder << 8) | ide.sector);
	} else {
		// CHS Addressing
		const int heads = ide.hpc[ide.drive];
		const int sectors = ide.spt[ide.drive];
		const int skip = ide.skip512[ide.drive];
        if(ide.sector<1 || ide.sector>sectors || ide.head>=heads)return -1;

		return ((((int64_t) ide.cylinder * heads) + ide.head) *
		    sectors) + (ide.sector - 1) + skip;
	}
}

/**
 * Move to the next sector using CHS addressing
 */
static void
ide_next_sector(void)
{
	if (ide.lba_cmd[ide.drive]) {
		// LBA Addressing
		uint32_t lba = (ide.head << 24) | (ide.cylinder << 8) | ide.sector;
		lba++;
		ide.head = (lba >> 24) & 0xf;
		ide.cylinder = (lba >> 8) & 0xffff;
		ide.sector = lba & 0xff;
	} else {
		// CHS Addressing
		ide.sector++;
		if (ide.sector == (ide.spt[ide.drive] + 1)) {
			ide.sector = 1;
			ide.head++;
			if (ide.head == ide.hpc[ide.drive]) {
				ide.head = 0;
				ide.cylinder++;
			}
		}
	}
}

/**
 * Given an open harddisc image, attempt to use a heuristic to determine
 * if the image is one of the 'bugged' (offset by 512 bytes/1 sector)
 * and also fill in the sectors per track and heads per cylinder values from
 * the image file (or use defaults if not valid)
 *
 * @param fh Open file handle
 * @param d drive number
 */
static void
ide_image_set_spt_hpc_skip512(FILE *fh, int d)
{
    /* Random data at 0xfc0 must not silently hide sector zero.
       Prefer a plausible ordinary FileCore record when both are present. */
    ide.skip512[d]=0;
    ide.spt[d]=63;
    ide.hpc[d]=16;
    for(int offset=0;offset<=1;offset++) {
        unsigned char rec[3];
        if(fseek(fh,0xdc0+512*offset,SEEK_SET) ||
           fread(rec,1,sizeof rec,fh)!=sizeof rec)
            fatal("Cannot read disc geometry");
        if(rec[0]!=9 || !rec[1] || !rec[2] || rec[2]>16)continue;
        ide.spt[d]=rec[1];ide.hpc[d]=rec[2];ide.skip512[d]=offset;
        break;
    }
    rpclog("IDE: drive %d: spt %d, hpc %d, offset %d sectors\n",
        d,ide.spt[d],ide.hpc[d],ide.skip512[d]);
}

extern const char *image_path;
unsigned image_reads,image_read_calls,image_writes;
/* Read ahead only within a guest command. Never defer guest writes.
 * Discard the buffer on switch, reset, a new read or any write. */
enum { READ_SECTORS=16 };
static uint8_t read_buffer[READ_SECTORS*512];
static long read_start;
static unsigned read_bytes;
static int read_sector(long addr){
    if(!read_bytes || addr<read_start || addr-read_start>=(long)read_bytes){
        unsigned n=ide.secount>READ_SECTORS?READ_SECTORS:ide.secount;
        if(n>(unsigned)((extent-addr)/512))n=(unsigned)((extent-addr)/512);
        read_bytes=0;
        if(!n || fseek(ide.hdfile[0],addr,SEEK_SET))return 0;
        image_read_calls++;
        read_start=addr;
        read_bytes=512*fread(read_buffer,512,n,ide.hdfile[0]);
        if(read_bytes<512)return 0;
    }
    memcpy(ide.buffer,read_buffer+(addr-read_start),512);
    return 1;
}
static int image_writable,write_remaining;
static int64_t write_sector;

/* Open an existing, fixed-size image exactly once. FileSwitch holds an
 * update handle across guest resets. Diagnostic runs default to read-only. */
int ide_open_image(const char *path,int writable)
{
    if(!path || !*path || ide.hdfile[0])return 0;
    FILE *f=fopen(path,writable?"r+b":"rb");
    if(!f)return 0;
#ifndef __riscos__
    if(flock(fileno(f),(writable?LOCK_EX:LOCK_SH)|LOCK_NB)){
        fclose(f);return 0;
    }
#endif
    if(fseek(f,0,SEEK_END) || (extent=ftell(f))<4096 || extent>2147483647L || extent%512){
        fclose(f);return 0;
    }
    ide.hdfile[0]=f;
    image_writable=writable;
    rpclog("IDE %s, %ld bytes\n",writable?"read/write":"read-only",extent);
    return 1;
}

void ide_close_image(void)
{
    if(ide.hdfile[0] && fclose(ide.hdfile[0]))
        error("Error closing ADFS HDD image");
    ide.hdfile[0]=NULL;
    read_bytes=0;
    extent=image_writable=write_remaining=0;
}

/* ADFS probes drive zero even on a CD-only system. Return an ATAPI
 * signature on an empty master without accepting IDENTIFY there. */
static int packet_signature(int drive){
    return config.cdromenabled && (drive || !ide.hdfile[0]);
}
static void packet_read_done(void){
    ide_irq_lower();
    if(ide.packetstatus==6 && ide.cdlen>0){
        ide.atastat=BUSY_STAT;ide.packetstatus=7;idecallback=20;
    }else packet_end(0);
}
static void packet_write_done(void){
    if(ide.packetstatus==4){
        if(ide.pos<ide.packlen)return;
        ide_irq_lower();packet_end(0);
    }else if(ide.pos>=12){
        ide.pos=0;ide.atastat=BUSY_STAT;ide.packetstatus=1;idecallback=60;
    }
}
void resetide(void)
{
    FILE *f=ide.hdfile[0];
    memset(&ide,0,sizeof ide);
    ide.hdfile[0]=f;
    ide.atastat=READY_STAT;
    read_bytes=0;
    idecallback=write_remaining=0;
    if(!f && image_path && *image_path && !ide_open_image(image_path,0))
        fatal("Cannot open disc (4 KiB to <2 GiB, whole sectors)");
    if(ide.hdfile[0])ide_image_set_spt_hpc_skip512(ide.hdfile[0],0);
    if(packet_signature(0)){ide.cylinder=0xeb14;ide.error=ide.secount=ide.sector=1;}
}

int ide_cd_idle(void){
    return !IDE_DRIVE_IS_CDROM(ide) || !(ide.atastat&(DRQ_STAT|BUSY_STAT));
}

static int accepting_write(void)
{
    return ide.command==WIN_WRITE && write_remaining && (ide.atastat&DRQ_STAT);
}

void writeidew(uint16_t val)
{
        if(!accepting_write() && ide.command!=WIN_PACKETCMD && ide.command!=WIN_FORMAT)return;
        if(!(ide.atastat&DRQ_STAT) || (ide.pos&1))return;
#ifdef _RPCEMU_BIG_ENDIAN
		val=(val>>8)|(val<<8);
#endif
        ide.buffer[ide.pos >> 1] = val;
        ide.pos+=2;

        if(ide.command==WIN_PACKETCMD){packet_write_done();return;}
        else if (ide.pos>=512)
        {
                ide.pos=0;
                ide.atastat = BUSY_STAT;
                idecallback=0;
                callbackide();
        }
}

void writeide(uint16_t addr, uint8_t val)
{
#ifndef __riscos__
        static unsigned trace_count;
        if(trace_count<120 && getenv("TRACE_IDE")) {
            trace_count++;
            rpclog("ATA write %03x value %02x drive %d status %x\n",addr,val,ide.drive,ide.atastat);
        }
#endif
        uint8_t *idebufferb = (uint8_t *) ide.buffer;

        switch (addr)
        {
        case 0x1F0: /* Data */
                if(!accepting_write() && ide.command!=WIN_PACKETCMD && ide.command!=WIN_FORMAT)return;
                if(!(ide.atastat&DRQ_STAT))return;
                idebufferb[ide.pos++]=val;
                if(ide.command==WIN_PACKETCMD){packet_write_done();return;}
                if (ide.pos>=512)
                {
                        ide.pos=0;
                        ide.atastat = BUSY_STAT;
                        idecallback=1000;
                }
                return;

        case 0x1F1: /* Features */
                ide.cylprecomp=val;
                return;

        case 0x1F2: /* Sector count */
                ide.secount=val;
                return;

        case 0x1F3: /* Sector */
                ide.sector=val;
                return;

        case 0x1F4: /* Cylinder low */
                ide.cylinder=(ide.cylinder&0xFF00)|val;
                return;

        case 0x1F5: /* Cylinder high */
                ide.cylinder=(ide.cylinder&0xFF)|(val<<8);
                return;

        case 0x1F6: /* Drive/Head */
                write_remaining=0;
                ide.head=val&0xF;
                if (((val>>4)&1)!=ide.drive)
                {
                        idecallback=0;
                        ide.atastat = READY_STAT;
                        ide.error=0;
                        ide.secount=1;
                        ide.sector=1;
                        ide.head=0;
                        ide.cylinder=packet_signature((val>>4)&1)?0xeb14:0;
                        if(ide.cylinder)ide.error=1;
                        ide.cylprecomp=0;
                        ide.reset = 0;
                        ide.command=0;
                        ide.packetstatus=0;
                        ide.packlen=0;
                        ide.cdlen=ide.cdpos=ide.pos=0;
                        memset(ide.buffer, 0, 512);
                        ide_irq_lower();
                }
                ide.drive=(val>>4)&1;
		if (ide.lba_cmd[ide.drive] != (val & 0x40)) {
			// prm bit 6 is LBA addressing flag, per command
			ide.lba_cmd[ide.drive] = val & 0x40;
			rpclog("IDE: Drive %d command using %s\n", ide.drive, ide.lba_cmd[ide.drive] ? "LBA Mode" : "CHS Mode");
		}
                ide.pos=0;
                ide.atastat = READY_STAT;
                return;

        case 0x1F7: /* Command register */
                read_bytes=0;
                write_remaining=idecallback=0;
                ide.command=val;ide.pos=ide.packetstatus=0;
                ide.error=0;
                switch (val)
                {
                case WIN_SRST: /* ATAPI Device Reset */
                        ide.atastat = READY_STAT;
                        idecallback=100;
                        return;

                case WIN_RESTORE:
                case WIN_SEEK:
                        ide.atastat = READY_STAT;
                        idecallback=100;
                        return;

                case WIN_READ:
                        if(!ide.secount)ide.secount=256;
                        ide.atastat = BUSY_STAT;
                        idecallback=200;
                        return;

                case WIN_WRITE:
                        if(!ide.secount)ide.secount=256;
                        write_sector=ide_get_sector();
                        /* Reject the entire range before asking for any data. */
                        if(!image_writable || ide.drive || !ide.hdfile[0] ||
                           write_sector<0 || write_sector+ide.secount>extent/512){
                            ide.error=ABRT_ERR;
                            ide.atastat=READY_STAT|ERR_STAT;
                            ide_irq_raise();
                            return;
                        }
                        write_remaining=ide.secount;
                        ide.atastat=READY_STAT|DRQ_STAT;
                        ide.pos=0;
                        return;

                case WIN_FLUSH:
                        ide.atastat=BUSY_STAT;
                        idecallback=10;
                        return;

                case WIN_VERIFY:
                        ide.atastat = BUSY_STAT;
                        idecallback=200;
                        return;

                case WIN_FORMAT:
                        ide.atastat = DRQ_STAT;
//                        idecallback=200;
                        ide.pos=0;
                        return;

                case WIN_SPECIFY: /* Initialize Drive Parameters */
                        ide.atastat = BUSY_STAT;
                        idecallback=200;
                        return;

                case WIN_PIDENTIFY: /* Identify Packet Device */
                case WIN_SETIDLE1: /* Idle */
                        ide.atastat = BUSY_STAT;
                        idecallback=200;
                        return;

                case WIN_IDENTIFY: /* Identify Device */
                        ide.atastat = BUSY_STAT;
                        idecallback=200;
                        return;

                case WIN_PACKETCMD: /* ATAPI Packet */
                        ide.packetstatus=0;
                        ide.atastat = BUSY_STAT;
                        idecallback=30;
                        ide.pos=0;
                        return;
                }
                /* Unsupported guest requests must fail at the controller,
                   never terminate the host task. Include SET FEATURES here. */
                ide.atastat=BUSY_STAT;
                idecallback=200;
                return;

        case 0x3F6: /* Device control */
                if(val&4)write_remaining=0;
                if ((ide.fdisk&4) && !(val&4))
                {
                        idecallback=500;
                        ide.reset = 1;
                        ide.atastat = BUSY_STAT;
//                        rpclog("IDE Reset\n");
                }
                ide.fdisk=val;
                return;
        }
        //fatal("Bad IDE write %04X %02X\n", addr, val);
}

uint8_t readide(uint16_t addr)
{
#ifndef __riscos__
        static unsigned trace_reads;
        if(trace_reads<100 && getenv("TRACE_IDE")){
            trace_reads++;
            rpclog("ATA reg %x status %x error %x sector %x count %x\n",
                addr,ide.atastat,ide.error,ide.sector,ide.secount);
        }
#endif
        /* No slave device in this profile. A floating slot must not
           repeat the master's reset signature and create a ghost :5. */
        if(ide.drive==1 && !ide.hdfile[1] && !IDE_DRIVE_IS_CDROM(ide))return 0;
        const uint8_t *idebufferb = (const uint8_t *) ide.buffer;
        uint8_t temp;

        switch (addr)
        {
        case 0x1F0: /* Data */
//                rpclog("Read data %08X ",ide.pos);
                if(ide.command==WIN_WRITE || !(ide.atastat&DRQ_STAT))return 0xff;
                if(ide.command==WIN_PACKETCMD){
                    if(ide.packetstatus!=6 && ide.packetstatus!=0xff)return 0xff;
                    temp=idebufferb[ide.pos++];
                    if(ide.pos>=ide.packlen)packet_read_done();
                    return temp;
                }
                temp=idebufferb[ide.pos++];
//                rpclog("%04X\n",temp);
                if (ide.pos>=512)
                {
                        ide.pos=0;
                        ide.atastat = READY_STAT;
//                        rpclog("End of transfer\n");
                }
                return temp;

        case 0x1F1: /* Error */
                return ide.error;

        case 0x1F2: /* Sector count */
                return (uint8_t)ide.secount;

        case 0x1F3: /* Sector */
                return (uint8_t)ide.sector;

        case 0x1F4: /* Cylinder low */
                return (uint8_t)(ide.cylinder&0xFF);

        case 0x1F5: /* Cylinder high */
                return (uint8_t)(ide.cylinder>>8);

        case 0x1F6: /* Drive/Head */
                return (uint8_t)(ide.head|(ide.drive<<4));

        case 0x1F7: /* Status */
                ide_irq_lower();
                return ide.atastat;

        case 0x3F6: /* Alternate Status */
                return ide.atastat;
        }
	//fatal("Bad IDE read %04X\n", addr);
	return 0;
}

uint16_t readidew(void)
{
        uint16_t temp;

        if(ide.command==WIN_WRITE || !(ide.atastat & DRQ_STAT))return 0xffff;
        if(ide.command==WIN_PACKETCMD && ide.packetstatus!=6 && ide.packetstatus!=0xff)return 0xffff;
        temp = ide.buffer[ide.pos >> 1];
	#ifdef _RPCEMU_BIG_ENDIAN
		temp=(temp>>8)|(temp<<8);
	#endif
        ide.pos+=2;
        if ((ide.pos>=512 && ide.command != WIN_PACKETCMD) || (ide.command == WIN_PACKETCMD && ide.pos>=ide.packlen))
        {
//                rpclog("Over! packlen %i %i\n",ide.packlen,ide.pos);
                ide.pos=0;
                if(ide.command==WIN_PACKETCMD)packet_read_done();
                else
                {
                        ide.atastat = READY_STAT;
                        ide.packetstatus=0;
                        if (ide.command == WIN_READ)
                        {
                                ide.secount--;
                                if (ide.secount)
                                {
                                        ide_next_sector();
                                        ide.atastat = BUSY_STAT;
                                        idecallback=0;
                                        callbackide();
                                }
                        }
                }
        }
        return temp;
}

#include "handoff.h"
HOST_VOID(callbackide)
void callbackide(void)
{
        TO_HOST(callbackide,NULL);
        int64_t addr;
        if (ide.reset)
        {
                ide.atastat = READY_STAT;
                /* The Risc PC ADFS driver checks the ATA diagnostic result
                   after software reset. A present drive reports 1 (passed). */
                ide.error=(ide.hdfile[ide.drive] || packet_signature(ide.drive))?1:0;
                ide.secount=1;
                ide.sector=1;
                ide.head=0;
                ide.cylinder=packet_signature(ide.drive)?0xeb14:0;
                ide.sense_key=ide.asc=ide.packetstatus=ide.pos=0;
                ide.reset = 0;
//                rpclog("Reset callback\n");
                return;
        }
        if(ide.command==WIN_IDENTIFY && packet_signature(ide.drive)){
            ide.cylinder=0xeb14;ide.secount=ide.sector=1;ide.head=0;
            goto abort_cmd;
        }
        if (ide.command == WIN_PACKETCMD && !IDE_DRIVE_IS_CDROM(ide)) goto abort_cmd;
        if (!ide.hdfile[ide.drive] && !IDE_DRIVE_IS_CDROM(ide)) goto abort_cmd;
        switch (ide.command)
        {
        case WIN_SRST: /*ATAPI Device Reset */
                ide.atastat = READY_STAT;
                ide.error=1; /*Device passed*/
                ide.secount = ide.sector = 1;
                if (IDE_DRIVE_IS_CDROM(ide)) {
                        ide.cylinder = 0xeb14;
                } else {
                        ide.cylinder = 0;
                }
                ide_irq_raise();
                return;

        case WIN_RESTORE:
        case WIN_SEEK:
                if (IDE_DRIVE_IS_CDROM(ide)) {
                        goto abort_cmd;
                }
                ide.atastat = READY_STAT;
                ide_irq_raise();
                return;

        case WIN_READ:
                if (IDE_DRIVE_IS_CDROM(ide)) {
                        goto abort_cmd;
                }
                addr = ide_get_sector() * 512;
                if (!ide.hdfile[ide.drive] || addr<0 || addr>extent-512 ||
                    ide.drive || !read_sector((long)addr))
                    goto abort_cmd;
                image_reads++;
                ide.pos=0;
                ide.atastat = DRQ_STAT;
                ide_irq_raise();
                return;

        case WIN_SETFEATURES:
                /* ADFS selects PIO 0 after IDENTIFY. The interface is
                   virtual, with no real controller timing to program. */
                if(!IDE_DRIVE_IS_CDROM(ide) && (ide.cylprecomp!=3 || ide.secount!=8))goto abort_cmd;
                ide.atastat=READY_STAT;
                ide.error=0;
                ide_irq_raise();
                return;
        case WIN_WRITE:
                if(!image_writable || ide.drive || !write_remaining ||
                   ide.atastat!=BUSY_STAT || ide.secount!=write_remaining ||
                   write_sector!=ide_get_sector() || write_sector<0 || write_sector>=extent/512)
                    goto abort_cmd;
                /* Report completion only after the full sector has reached
                 * the host filing system. Never extend the supplied image. */
                if(fseek(ide.hdfile[0],(long)(write_sector*512),SEEK_SET) ||
                   fwrite(ide.buffer,1,512,ide.hdfile[0])!=512 || fflush(ide.hdfile[0])){
                    rpclog("IDE write failed at sector %ld\n",(long)write_sector);
                    goto abort_cmd;
                }
                image_writes++;
                ide.secount=--write_remaining;
                ide.pos=0;
                ide.atastat=READY_STAT;
                if(write_remaining){
                    write_sector++;
                    ide_next_sector();
                    ide.atastat|=DRQ_STAT;
                }
                ide_irq_raise();
                return;
        case WIN_FLUSH:
                if(ide.drive || (image_writable && fflush(ide.hdfile[0])))goto abort_cmd;
                ide.atastat=READY_STAT;
                ide_irq_raise();
                return;
        case WIN_VERIFY:
                if (IDE_DRIVE_IS_CDROM(ide)) {
                        goto abort_cmd;
                }
                ide.pos=0;
                ide.atastat = READY_STAT;
                ide_irq_raise();
                return;

        case WIN_FORMAT: goto abort_cmd;
        case WIN_SPECIFY: /* Initialize Drive Parameters */
                if (IDE_DRIVE_IS_CDROM(ide)) {
                        goto abort_cmd;
                }
                if(ide.secount<1 || ide.secount>255)goto abort_cmd;
                ide.spt[ide.drive] = ide.secount;
                ide.hpc[ide.drive] = ide.head + 1;
                ide.atastat = READY_STAT;
                ide_irq_raise();
                return;

        case WIN_PIDENTIFY: /* Identify Packet Device */
                if (IDE_DRIVE_IS_CDROM(ide)) {
                        ide_atapi_identify();
                        ide.pos=0;
                        ide.error=0;
                        ide.atastat = DRQ_STAT;
                        ide_irq_raise();
                        return;
                }
                goto abort_cmd;

        case WIN_SETIDLE1: /* Idle */
                if(!IDE_DRIVE_IS_CDROM(ide))goto abort_cmd;
                ide.atastat=READY_STAT;ide_irq_raise();return;

        case WIN_IDENTIFY: /* Identify Device */
                ide_identify();
                ide.pos=0;
                ide.atastat = DRQ_STAT;
                ide_irq_raise();
                return;

        case WIN_PACKETCMD: /* ATAPI Packet */
//                rpclog("Packet callback! %i\n",ide.packetstatus);
                if (!ide.packetstatus)
                {
                        ide.pos=0;
                        ide.secount=1;ide.error=0;
                        ide.atastat = DRQ_STAT;
                        ide_irq_raise();
//                        rpclog("Preparing to recieve packet max DRQ count %04X\n",ide.cylinder);
                }
                else if (ide.packetstatus==1)
                {
                        ide.atastat = BUSY_STAT;
                        atapicommand();
//                        exit(-1);
                }
                else if (ide.packetstatus==2)
                {
                        ide.atastat = READY_STAT;
                        ide_irq_raise();
                }
                else if (ide.packetstatus==3)
                {
                        ide.atastat = DRQ_STAT;
//                        rpclog("Recieve data packet!\n");
                        ide_irq_raise();
                        ide.packetstatus=0xFF;
                }
                else if (ide.packetstatus==4)
                {
                        ide.atastat = DRQ_STAT;
//                        rpclog("Send data packet!\n");
                        ide_irq_raise();
//                        ide.packetstatus=5;
                        ide.pos=0;
                }
                else if(ide.packetstatus==7)callreadcd();
                else if (ide.packetstatus==6) /*READ CD callback*/
                {
                        ide.atastat = DRQ_STAT;
//                        rpclog("Recieve data packet 6!\n");
                        ide_irq_raise();
//                        ide.packetstatus=0xFF;
                }
                else if (ide.packetstatus==0x80) /*Error callback*/
                {
                        ide.atastat = READY_STAT | ERR_STAT;
                        ide_irq_raise();
                }
                return;
        }

abort_cmd:
        write_remaining=0;
	ide.atastat = READY_STAT | ERR_STAT;
	ide.error = ABRT_ERR;
	ide_irq_raise();
}

/* ATAPI data CDs. Drive selection, transfer-mode negotiation and
 * persistent sense data adapted from David Ramsden's Extended PR #289.
 * This backend deliberately has no host CD audio or device passthrough. */
void atapi_discchanged(void){ide.discchanged=1;}
static void packet_end(int error){
    ide.packetstatus=error?0x80:2;
    ide.atastat=BUSY_STAT;
    ide.secount=3;ide.pos=ide.packlen=0;
    idecallback=30;
}
static void packet_error(unsigned key,unsigned asc){
    ide.error=(key<<4)|ABRT_ERR|(key==SENSE_UNIT_ATTENTION?MCR_ERR:0);
    ide.sense_key=key;ide.asc=asc;
    packet_end(1);
}
static int medium_ready(void){
    if(atapi && atapi->ready())return 1;
    if(ide.discchanged)packet_error(SENSE_UNIT_ATTENTION,0x28);
    else packet_error(SENSE_NOT_READY,ASC_MEDIUM_NOT_PRESENT);
    ide.discchanged=0;
    return 0;
}
static void packet_data(unsigned n,unsigned limit,int reading){
    if(n>limit)n=limit;
    if(!n){packet_end(0);return;}
    if(n&1)((uint8_t *)ide.buffer)[n]=0;
    ide.packetstatus=reading?6:3;
    ide.cylinder=ide.packlen=n;
    ide.secount=2;ide.pos=0;
    ide.atastat=BUSY_STAT;
    idecallback=30;
}
/* Called only by callbackide, including subsequent blocks of READ CD. */
static void callreadcd(void){
    if(!medium_ready())return;
    if(!iso_sector((uint8_t *)ide.buffer,ide.cdpos)){
        packet_error(3,0x11);return;
    }
    ide.cdpos++;ide.cdlen--;
    packet_data(2048,2048,1);
}
static void atapicommand(void){
    uint8_t p[12],*b=(uint8_t *)ide.buffer;
    memcpy(p,b,sizeof p);
    unsigned limit=(p[7]<<8)|p[8];
    unsigned lba=((uint32_t)p[2]<<24)|(p[3]<<16)|(p[4]<<8)|p[5];
    int msf=p[1]&2;
    memset(b,0,2048);
    switch(p[0]){
    case GPCMD_REQUEST_SENSE:
        b[0]=0x70;b[2]=ide.sense_key;b[7]=10;b[12]=ide.asc;
        ide.sense_key=SENSE_NONE;ide.asc=0;
        packet_data(18,p[4],0);return;
    case GPCMD_INQUIRY:
        b[0]=5;b[1]=0x80;b[3]=2;b[4]=31;
        ide_padstr8(b+8,8,"RPCEmu");ide_padstr8(b+16,16,"RPCEmuCD");
        ide_padstr8(b+32,4,"v1.0");
        packet_data(36,p[4],0);return;
    case GPCMD_SET_SPEED:case 0x1e: /* PREVENT/ALLOW MEDIUM REMOVAL */
        packet_end(0);return;
    case GPCMD_START_STOP_UNIT:
        if((p[4]&3)==2)iso_close();
        packet_end(0);return;
    case GPCMD_MODE_SENSE_10:{
        unsigned page=p[2]&63;
        unsigned end=ide_atapi_mode_sense(8);
        if(page!=GPMODE_ALL_PAGES){
            unsigned i=8;
            while(i<end && b[i]!=page)i+=b[i+1]+2;
            if(i>=end){packet_error(SENSE_ILLEGAL_REQUEST,0x24);return;}
            unsigned len=b[i+1]+2;
            memmove(b+8,b+i,len);end=8+len;
        }
        b[1]=end-2;b[2]=1;
        packet_data(end,limit,0);return;
    }
    case GPCMD_MODE_SELECT_10:
        if(!limit){packet_end(0);return;}
        ide.packlen=limit;ide.packetstatus=4;ide.cylinder=limit;
        ide.secount=0;ide.pos=0;idecallback=30;return;
    }
    if(!medium_ready())return;
    switch(p[0]){
    case GPCMD_TEST_UNIT_READY:case GPCMD_SEEK:
        packet_end(0);return;
    case GPCMD_READ_TOC_PMA_ATIP:{
        if((p[2]&15)>1 || (p[9]&0x80)){packet_error(SENSE_ILLEGAL_REQUEST,0x24);return;}
        unsigned n=atapi->readtoc(b,p[6],msf);
        if((p[2]&15)==1 || (p[9]&0x40)){n=12;b[0]=0;b[1]=10;}
        packet_data(n,limit,0);return;
    }
    case 0x25:{ /* READ CAPACITY */
        unsigned last=iso_blocks()-1;
        b[0]=last>>24;b[1]=last>>16;b[2]=last>>8;b[3]=last;b[6]=8;
        packet_data(8,8,0);return;
    }
    case GPCMD_READ_CD:case 0x28:case 0xa8:{ /* READ CD, READ(10), READ(12) */
        unsigned count=limit;
        if(p[0]==GPCMD_READ_CD){
            if(p[9]!=0x10 || p[10]){packet_error(SENSE_ILLEGAL_REQUEST,0x24);return;}
            count|=(unsigned)p[6]<<16;
        }else if(p[0]==0xa8)count=((uint32_t)p[6]<<24)|(limit<<8)|p[9];
        if(!count){packet_end(0);return;}
        if(lba>=iso_blocks() || count>iso_blocks()-lba){
            packet_error(SENSE_ILLEGAL_REQUEST,0x21);return;
        }
        ide.cdpos=lba;ide.cdlen=count;callreadcd();return;
    }
    case GPCMD_READ_HEADER:
        b[0]=1;
        if(msf){
            unsigned a=lba+150;
            b[5]=a/4500;b[6]=(a/75)%60;b[7]=a%75;
        }else memcpy(b+4,p+2,4);
        packet_data(8,limit,0);return;
    case GPCMD_READ_SUBCHANNEL:
        b[1]=0x15;b[3]=12;b[4]=1;b[5]=0x14;b[6]=1;b[7]=1;
        packet_data(16,limit,0);return;
    default:packet_error(SENSE_ILLEGAL_REQUEST,ASC_ILLEGAL_OPCODE);return;
    }
}
