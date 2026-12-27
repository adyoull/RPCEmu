/* SPDX-License-Identifier: GPL-2.0-or-later
 * Native EtherRPCEm adapter. Podule layout and SWI ABI from RPCEmu
 * Extended v2.0.0 network.c and network-nat.c. No guest-owned host fds. */
#include "rpcemu.h"
#include "arm.h"
#include "mem.h"
#include "cp15.h"
#include "podules.h"
#include "net.h"
#include "access.h"
#include "platform.h"
#include "profile.h"
#include "guest_subnet.h"
#include <sys/time.h>
#include <sys/select.h>
#include <arpa/inet.h>
#include <signal.h>
#include "slirp/libslirp.h"
#include "modules.h"
#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
unsigned net_time_ms(void){return 10u*(unsigned)_swi(OS_ReadMonotonicTime,_RETURN(0));}
#endif

#define QSIZE 64
#define MAX_FRAME 1514
static Slirp *stack;
static podule *card;
static uint8_t image[64+MODULE_SIZE(mod_etherrpcem)];
static struct packet {uint16_t n;uint8_t data[MAX_FRAME];} rx[QSIZE];
static unsigned first,queued;
unsigned net_registered,net_tx,net_rx,net_drops,net_errors;
uint8_t net_mac[6];

static void put32(uint8_t *p,uint32_t n) {
    p[0]=n;p[1]=n>>8;p[2]=n>>16;p[3]=n>>24;
}
static unsigned be16(const uint8_t *p){return p[0]*256u+p[1];}
static uint8_t read_card(podule *p,PoduleIoType type,uint32_t address){
    if(type==PODULE_IO_TYPE_EASI){
        unsigned index=(address&0xffffffu)>>2;
        return index<sizeof image?image[index]:0;
    }
    if(type==PODULE_IO_TYPE_IOC && !(address&0x3ffc))return 0xfa|!!p->irq;
    return 0xff;
}
uint32_t net_address(void) {
    /* Locally administered, unicast. Each machine has its own private NAT. */
    uint32_t hash=2166136261u;
    for(const char *s=profile.name;*s;s++)hash=(hash^(uint8_t)*s)*16777619u;
    net_mac[0]=2;net_mac[1]=0x52;put32(net_mac+2,hash);
    return guest_subnet_guest(net_mac);
}
void net_close(void){
    access_stop();
    if(stack)slirp_cleanup(stack);
    stack=NULL;card=NULL;
    first=queued=net_registered=0;
}
void net_reset(void){
    net_close();
    if(config.network_type!=NetworkType_NAT)return;
    static const char desc[]="RPCEmu Ethernet";
    image[1]=3;image[3]=3;image[12]=1;
    put32(image+16,0xf5|(sizeof desc<<8)); put32(image+20,36);
    put32(image+24,0x81|(MODULE_SIZE(mod_etherrpcem)<<8));put32(image+28,64);
    memcpy(image+36,desc,sizeof desc);
    module_bytes(image+64,mod_etherrpcem,MODULE_SIZE(mod_etherrpcem));
    card=addpodule(NULL,NULL,NULL,NULL,NULL,read_card,NULL,NULL);
    if(!card)fatal("No podule slot for EtherRPCEm");
    uint32_t ip=net_address();
    struct in_addr base={htonl(GUEST_NET_ADDR)},mask={htonl(GUEST_NET_MASK)};
    struct in_addr gw={htonl(GUEST_NET_GATEWAY)},dns={htonl(GUEST_NET_DNS)},lease={htonl(ip)};
    signal(SIGPIPE,SIG_IGN);
    stack=slirp_init(0,base,mask,gw,profile.name,NULL,NULL,lease,dns,NULL);
    if(!stack)fatal("Cannot initialise NAT");
    const char *failure=access_start(ip);
    if(failure)report_error(failure);
    char addr[16];guest_subnet_format(ip,addr,sizeof addr);
    rpclog("EtherRPCEm NAT rpcem0 DHCP %s/10 gateway 100.64.0.1 DNS 100.64.0.2\n",addr);
}
#include "handoff.h"
HOST_VOID(net_poll)
void net_poll(void){
    if(!stack || !net_registered)return;
    TO_HOST(net_poll,NULL);
    fd_set rd,wr,exc;
    FD_ZERO(&rd);FD_ZERO(&wr);FD_ZERO(&exc);
    int highest=-1;
    struct timeval timeout={0,0};
    slirp_select_fill(stack,&highest,&rd,&wr,&exc);
    access_select(&highest,&rd);
    int ready=highest<0?0:select(highest+1,&rd,&wr,&exc,&timeout);
    if(ready<0)net_errors++;
    access_poll(&rd,ready>0);
    slirp_select_poll(stack,&rd,&wr,&exc,ready<=0);
}
unsigned net_room(void){return net_registered?QSIZE-queued:0;}
int slirp_can_output(void *ctx){
    (void)ctx;
    return net_registered && queued<QSIZE;
}
void slirp_output(void *ctx,const uint8_t *data,int n){
    if(!slirp_can_output(ctx) || n<14 || n>MAX_FRAME){net_drops++;return;}
    struct packet *p=&rx[(first+queued)%QSIZE];
    memcpy(p->data,data,n);p->n=n;
    if(!queued++)podule_irq_raise(card);
}
/* Validate every translated guest page before touching it. The
 * private SWI never accepts a host address or a device register. */
static int range_ok(uint32_t a,unsigned n,int writing){
    if(!n)return 1;
    if(!a || n-1>UINT32_MAX-a || n>MAX_FRAME)return 0;
    for(;;){
        uint32_t event=arm.event;
        uint32_t phys=mmu?translateaddress2(a,writing,0):a;
        int fault=arm.event&0x40;
        arm.event=event;
        if(fault || (!mem_guest_ram(phys) && (writing || phys>=ROMSIZE)))return 0;
        unsigned step=4096-(a&4095);
        if(n<=step)return 1;
        a+=step;n-=step;
    }
}
static int copy_in(uint8_t *dst,uint32_t src,unsigned n){
    if(!range_ok(src,n,0))return 0;
    for(unsigned i=0;i<n;i++)dst[i]=mem_read8(src+i);
    return 1;
}
static void copy_out(uint32_t dst,const uint8_t *src,unsigned n){
    for(unsigned i=0;i<n;i++)mem_write8(dst+i,src[i]);
}
static int accepted(const uint8_t *p,unsigned len){
    if(be16(p+12)==0x806)return len>=42 && p[18]==6 && p[19]==4;
    if(be16(p+12)!=0x800 || len<34)return 0;
    const uint8_t *ip=p+14;
    unsigned size=be16(ip+2);
    if(ip[0]!=0x45 || size>len-14 || size<28 || (be16(ip+6)&0x3fff))return 0;
    if(ip[9]==17 && be16(ip+24)!=size-20)return 0;
    /* Only DHCP broadcasts belong on this private link. */
    if(ip[9]==17 && be16(ip+22)==67)return size>=264;
    if(ip[16]>=224 || !ip[16] || ip[16]==127)return 0;
    uint32_t dst=be16(ip+16)*65536u+be16(ip+18);
    /* Slirp otherwise aliases unused addresses on the virtual subnet
     * to loopback. Expose only the gateway and the DNS service. */
    if(guest_subnet_contains(dst) && dst!=GUEST_NET_GATEWAY){
        if(dst!=GUEST_NET_DNS || (ip[9]!=17 && ip[9]!=6) || be16(ip+22)!=53)return 0;
    }
    if(ip[9]==17)return 1;
    if(ip[9]==6)return size>=40 && (ip[32]>>4)>=5 && (ip[32]>>4)*4<=size-20;
    return ip[9]==1 && ip[20]==8 && dst==GUEST_NET_GATEWAY;
}
static int transmit(uint32_t *r){
    uint32_t mb=r[2];
    uint8_t frame[MAX_FRAME];
    if(!copy_in(frame,r[3],6))return 0;
    if(r[4]){if(!copy_in(frame+6,r[4],6))return 0;}
    else memcpy(frame+6,net_mac,6);
    frame[12]=r[5]>>8;frame[13]=r[5];
    unsigned used=14;
    for(unsigned count=0;mb;count++){
        if(count>=128 || (mb&3) || !range_ok(mb,16,0))return 0;
        uint32_t bytes=mem_read32(mb+12),offset=mem_read32(mb+8);
        /* DCI offsets are relative, and can point backwards. */
        if(bytes>MAX_FRAME-used || !copy_in(frame+used,mb+offset,bytes))return 0;
        used+=bytes;mb=mem_read32(mb);
    }
    if(net_share && access_tx(frame,used)){net_tx++;return 1;}
    if(!accepted(frame,used)){net_drops++;return 1;}
    net_tx++;
    slirp_input(stack,frame,used);
    return 1;
}
static void receive(uint32_t *r){
    uint32_t mb=r[2],hdr=r[3];
    r[1]=0;
    if(!queued)return;
    struct packet *p=&rx[first];
    first=(first+1)%QSIZE;
    if(--queued)podule_irq_raise(card);else podule_irq_lower(card);
    unsigned n=p->n-14;
    if((mb&3) || !range_ok(mb,24,1) || !range_ok(hdr,36,1) || n>mem_read32(mb+20)){
        net_drops++;return;
    }
    uint32_t off=mem_read32(mb+16);
    if(!range_ok(mb+off,n,1)){net_drops++;return;}
    uint8_t h[36]={0};
    memcpy(h+8,p->data+6,6);memcpy(h+16,p->data,6);
    put32(h+24,be16(p->data+12));
    copy_out(hdr,h,sizeof h);
    copy_out(mb+off,p->data+14,n);
    mem_write32(mb+8,off);mem_write32(mb+12,n);
    r[1]=1;net_rx++;
}
#include "handoff.h"
HOST_ARG(net_swi,uint32_t *)
void net_swi(uint32_t *r){
    TO_HOST(net_swi,r);
    uint32_t reason=r[0],error=r[1];
    if(!stack || !card)return;
    r[0]=0;
    switch(reason){
    case 0: if(net_registered && transmit(r))return;break;
    case 1: receive(r);return;
    case 2:
        net_registered=!!r[2];
        if(!net_registered){queued=first=0;podule_irq_lower(card);}
        else rpclog("EtherRPCEm driver registered\n");
        return;
    case 3: if(r[2])podule_irq_raise(card);else podule_irq_lower(card);return;
    case 4:
        if(range_ok(r[2],6,1)){copy_out(r[2],net_mac,6);return;}
        break;
    default:break;
    }
    static const uint8_t message[]="Bad network request";
    net_errors++;
    if(range_ok(error,sizeof message,1)){copy_out(error,message,sizeof message);r[0]=error;}
    else r[0]=UINT32_MAX;
}
