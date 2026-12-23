/* SPDX-License-Identifier: GPL-2.0-or-later
 * Access+ for the native EtherRPCEm adapter. Based on Andrew Timmins'
 * RPCEmu Extended 2.0.0 broadcast_relay.c (C) 2025 Andy Timmins.
 * Only the three Access UDP services are relayed. Single Wimp thread.
 */
#include "access.h"
#include "net.h"
#include "guest_subnet.h"
#include "profile.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
#endif
extern int os_socket(int,int,int);
extern uint32_t os_get_time_ms(void);

enum { DISCOVERY=32770, MANAGEMENT=32771, FILES=49171, LINK=49280,
       MAX_UDP=65507, HEADER=12, PART=1480, SLOTS=4 };
static const uint16_t ports[3]={DISCOVERY,MANAGEMENT,FILES};
static int sockets[3]={-1,-1,-1};
static uint32_t host,mask,remote,guest,hello,last_reply;
static int active,online;
static uint16_t ident;
int net_share;
char net_peer[16];
unsigned access_sent,access_received,access_dropped;

/* Complete datagrams only. No forwarding of arbitrary IP fragments. */
static struct assembly {
    uint32_t dst,started;
    unsigned id,next,size;
    uint8_t data[8+MAX_UDP];
} pending[SLOTS];
static uint8_t wire[65536];
static uint32_t interval;
static unsigned counts[4];

static unsigned read16(const uint8_t *p){return ((unsigned)p[0]<<8)|p[1];}
static uint32_t read32(const uint8_t *p){return (read16(p)<<16)|read16(p+2);}
static void set16(uint8_t *p,unsigned x){p[0]=x>>8;p[1]=x;}
static void set32(uint8_t *p,uint32_t x){set16(p,x>>16);set16(p+2,x);}
static unsigned checksum(const uint8_t *p,unsigned n,uint32_t sum){
    while(n>=2){sum+=read16(p);p+=2;n-=2;}
    if(n)sum+=*p<<8;
    while(sum>>16)sum=(sum&65535)+(sum>>16);
    return 65535-sum;
}
static int service(unsigned p){
    for(int i=0;i<3;i++)if(ports[i]==p)return i;
    return -1;
}
static int permitted(uint32_t ip,uint32_t m){
    uint32_t inv=~m;
    if(inv<3 || (inv&(inv+1)) || !(ip&inv) || (ip&inv)==inv)return 0;
#ifdef ACCESS_LOOP_TEST
    if(ip==0x7f000001u && m==0xff000000u)return 1;
#endif
    return ((ip>>24)==10 && inv<=0xffffffu) ||
           ((ip>>20)==0xac1 && inv<=0xfffffu) ||
           ((ip>>16)==0xc0a8 && inv<=0xffffu);
}
static int neighbour(uint32_t ip){
    return (ip&mask)==(host&mask) && ip!=host && ip!=(host&mask) && ip!=(host|~mask);
}
/* The helper has its own LAN address, so the physical Pi is a peer
 * too. In direct mode ignore our own broadcasts. */
static int peer_ok(uint32_t ip){
    return remote ? (ip==host || (neighbour(ip) && ip!=remote)) : neighbour(ip);
}
static int budget(int incoming,int broadcast){
    uint32_t now=os_get_time_ms();
    if(now-interval>=1000){memset(counts,0,sizeof counts);interval=now;}
    return ++counts[incoming*2+broadcast]<=(broadcast?100u:20000u);
}
static uint32_t parse(const char *s){
    struct in_addr a;
    if(!*s || strspn(s,"0123456789.")!=strlen(s) || !inet_aton(s,&a))return 0;
    char canonical[16];
    guest_subnet_format(ntohl(a.s_addr),canonical,sizeof canonical);
    return !strcmp(s,canonical)?ntohl(a.s_addr):0;
}
#ifdef __riscos__
static uint32_t variable(const char *name){
    char buf[40];int n;
    if(_swix(OS_ReadVarVal,_INR(0,4)|_OUT(2),name,buf,sizeof buf-1,0,3,&n) ||
       n<=0 || n>=(int)sizeof buf)return 0;
    buf[n]=0;
    return parse(buf);
}
#endif
static int interface_address(void){
#ifdef ACCESS_LOOP_TEST
#if defined(ACCESS_PAIR_TEST)
    /* Two test guests share a simulated peer at the SLiRP gateway.
     * No host address is used and no guest boot disc is required. */
    if(getenv("TEST_PAIR")){host=GUEST_NET_GATEWAY;mask=GUEST_NET_MASK;return 1;}
#endif
    host=0x7f000001u;mask=0xff000000u;
    return 1;
#endif
    char path[96],ip[32],bits[32],extra;
    snprintf(path,sizeof path,"%sAccessNet",profile.dir);
    FILE *f=fopen(path,"r");
    if(f){
        char line[96];
        int ok=fgets(line,sizeof line,f) && sscanf(line,"%31s %31s %c",ip,bits,&extra)==2;
        fclose(f);
        if(!ok)return 0;
        host=parse(ip);mask=parse(bits);
    }else{
#ifdef __riscos__
        host=variable("Inet$EtherIPAddr");
        mask=variable("Inet$EtherIPMask");
#else
        return 0;
#endif
    }
    return permitted(host,mask);
}
void access_stop(void){
    for(int i=0;i<3;i++){
        if(sockets[i]>=0)close(sockets[i]);
        sockets[i]=-1;
    }
    active=online=0;
    for(int i=0;i<SLOTS;i++)pending[i].next=0;
}
static const char *failed(const char *reason){access_stop();return reason;}
static struct sockaddr_in endpoint(uint32_t ip,unsigned port){
    struct sockaddr_in a;
    memset(&a,0,sizeof a);a.sin_family=AF_INET;
    a.sin_addr.s_addr=htonl(ip);a.sin_port=htons(port);
    return a;
}
const char *access_start(uint32_t address){
    access_stop();
    access_sent=access_received=access_dropped=0;
    if(!net_share)return NULL;
    guest=address;
    if(!interface_address())
        return "ShareFS needs the Pi's private IPv4 address and mask. See AccessNet in !Help. NAT remains on.";
    remote=parse(net_peer);
    if(*net_peer && (!remote || !neighbour(remote)))
        return "ShareFS relay must be a different computer on the Pi's IPv4 subnet. NAT remains on.";
    for(int i=0;i<(remote?1:3);i++){
        int fd=sockets[i]=os_socket(AF_INET,SOCK_DGRAM,0);
        if(fd<0)return failed("Cannot create ShareFS sockets. Check the host Internet stack. NAT remains on.");
        int one=1,space=131072;
        if(!remote && setsockopt(fd,SOL_SOCKET,SO_BROADCAST,&one,sizeof one)<0)
            return failed("ShareFS could not enable LAN broadcast. NAT remains on.");
        setsockopt(fd,SOL_SOCKET,SO_RCVBUF,&space,sizeof space);
        setsockopt(fd,SOL_SOCKET,SO_SNDBUF,&space,sizeof space);
        /* No SO_REUSEADDR. Do not take traffic away from the Pi's own Freeway. */
        struct sockaddr_in a=endpoint(remote?host:INADDR_ANY,remote?LINK:ports[i]);
#ifdef ACCESS_LOOP_TEST
        a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
#ifdef ACCESS_PAIR_TEST
        if(getenv("TEST_CLIENT"))a.sin_port=htons(LINK+2);
#endif
#endif
        if(bind(fd,(struct sockaddr *)&a,sizeof a)<0)
            return failed(remote?"Cannot bind ShareFS link on UDP 49280. Check AccessNet or another instance. NAT remains on.":
                "ShareFS ports unavailable. If the host uses Access, enter a relay IP in Choices. NAT remains on.");
        if(remote){
#ifdef ACCESS_LOOP_TEST
            a=endpoint(INADDR_LOOPBACK,LINK+1);
#else
            a=endpoint(remote,LINK);
#endif
            if(connect(fd,(struct sockaddr *)&a,sizeof a)<0)
                return failed("Cannot reach ShareFS relay. NAT remains on.");
        }
    }
    active=1;hello=os_get_time_ms()-3000u;
    memset(counts,0,sizeof counts);
    return NULL;
}
const char *access_status(void){
    if(!net_share)return net_registered?" NAT":" NAT?";
    if(!active)return " NAT (ShareFS off)";
    if(!net_registered)return " ShareFS?";
    if(remote && !online)return " ShareFS waiting";
    return remote?" ShareFS relay":" ShareFS LAN";
}
void access_select(int *maxfd,fd_set *rd){
    for(int i=0;i<3;i++)if(sockets[i]>=0){
        FD_SET(sockets[i],rd);
        if(*maxfd<sockets[i])*maxfd=sockets[i];
    }
}

/* Put an entire UDP datagram on the private Ethernet link, reserving
 * enough RX slots for all fragments before raising the first IRQ. */
static void inject(uint32_t src,unsigned sport,unsigned dport,const uint8_t *data,unsigned n){
    int broad=dport==DISCOVERY;
    unsigned total=8+n;
    if(!peer_ok(src) || service(dport)<0 || service(sport)<0 ||
       !n || n>MAX_UDP || !budget(1,broad) || net_room()<(total+PART-1)/PART){
        access_dropped++;return;
    }
    uint8_t frame[1514]={0},*ip=frame+14,*u=ip+20;
    if(broad)memset(frame,255,6);else memcpy(frame,net_mac,6);
    frame[6]=0x52;frame[7]=0x55;set32(frame+8,GUEST_NET_GATEWAY);
    set16(frame+12,0x800);
    ip[0]=0x45;set16(ip+4,++ident);ip[8]=64;ip[9]=17;
    set32(ip+12,src);set32(ip+16,broad?GUEST_NET_BROADCAST:guest);
    for(unsigned off=0;off<total;off+=PART){
        unsigned len=total-off>PART?PART:total-off;
        set16(ip+2,20+len);set16(ip+6,(off>>3)|(off+len<total?0x2000:0));
        set16(ip+10,0);set16(ip+10,checksum(ip,20,0));
        if(!off){
            set16(u,sport);set16(u+2,dport);set16(u+4,total);set16(u+6,0);
            memcpy(u+8,data,len-8);
        }else memcpy(u,data+off-8,len);
        slirp_output(NULL,frame,34+len);
    }
    access_received++;
}
void access_poll(fd_set *rd,int ready){
    if(!active)return;
    uint32_t now=os_get_time_ms();
    if(remote){
        if(now-hello>=3000){
            static const char ping[HEADER]="SFS1";
            send(sockets[0],ping,sizeof ping,0);
            hello=now;
        }
        if(online && now-last_reply>10000)online=0;
    }
    if(!ready)return;
    for(int i=0;i<3;i++){
        int fd=sockets[i];
        if(fd<0 || !FD_ISSET(fd,rd))continue;
        struct sockaddr_in a;
        socklen_t alen=sizeof a;
        int n=recvfrom(fd,wire,sizeof wire,0,(struct sockaddr *)&a,&alen);
        if(n<=0)continue;
        if(!remote){
            inject(ntohl(a.sin_addr.s_addr),ntohs(a.sin_port),ports[i],wire,n);
        }else if(n>=HEADER && !memcmp(wire,"SFS1",4)){
            last_reply=now;online=1;
            if(n>HEADER)inject(read32(wire+4),read16(wire+8),read16(wire+10),wire+HEADER,n-HEADER);
        }
    }
}
static void forward(uint32_t dst,const uint8_t *udp,unsigned len,int broad){
    unsigned sport=read16(udp),dport=read16(udp+2);
    int index=service(sport);
    if(index<0 || service(dport)<0 || len<=8 || len-8>MAX_UDP ||
       read16(udp+4)!=len || !budget(0,broad)){
        access_dropped++;return;
    }
    if(read16(udp+6) && checksum(udp,len,(guest>>16)+(guest&65535)+
            (dst>>16)+(dst&65535)+17+len)){access_dropped++;return;}
    unsigned n=len-8;
    int sent;
    if(remote){
        if(n+HEADER>MAX_UDP){access_dropped++;return;}
        memcpy(wire,"SFS1",4);set32(wire+4,broad?0xffffffffu:dst);
        set16(wire+8,sport);set16(wire+10,dport);
        memcpy(wire+HEADER,udp+8,n);
        n+=HEADER;
        sent=send(sockets[0],wire,n,0);
    }else{
        struct sockaddr_in a=endpoint(broad?(host|~mask):dst,dport);
        sent=sendto(sockets[index],udp+8,n,0,(struct sockaddr *)&a,sizeof a);
    }
    if(sent==(int)n)access_sent++;else access_dropped++;
}
/* Intercept only validated guest UDP on the configured subnet. Handled
 * unicast must not also reach SLiRP through a second source socket. */
int access_tx(const uint8_t *frame,unsigned bytes){
    if(!active || bytes<35 || read16(frame+12)!=0x800)return 0;
    const uint8_t *ip=frame+14,*u=ip+20;
    if(ip[0]!=0x45 || ip[9]!=17 || read32(ip+12)!=guest)return 0;
    uint32_t dst=read32(ip+16);
    int broad=dst==GUEST_NET_BROADCAST || dst==0xffffffffu || dst==(host|~mask);

    unsigned size=read16(ip+2),bits=read16(ip+6),id=read16(ip+4);
    unsigned off=(bits&8191)*8,n=size-20;
    int more=!!(bits&8192);
    if(size<=20 || size>bytes-14 || (bits&0x8000) || checksum(ip,20,0))return 0;
    if(!off && (n<8 || service(read16(u+2))<0 || service(read16(u))<0))return 0;
    if(!broad && !peer_ok(dst)){
        if(off)return 0;
        access_dropped++;return 1;
    }
    if(!off && !more){forward(dst,u,n,broad);return 1;}
    if(broad || (more && (n&7)) || (bits&0x4000))return 0;
    uint32_t now=os_get_time_ms();
    struct assembly *slot=NULL;
    for(int i=0;i<SLOTS;i++){
        struct assembly *a=&pending[i];
        if(a->next && now-a->started>8000)a->next=0;
        if(a->next && a->id==id && a->dst==dst){slot=a;break;}
        if(!a->next && !slot)slot=a;
    }
    if(!slot || (off && (!slot->next || slot->id!=id || slot->dst!=dst)))return 0;
    if(!off){
        slot->id=id;slot->dst=dst;slot->started=now;slot->size=read16(u+4);slot->next=0;
    }
    if(slot->next!=off || slot->size>sizeof slot->data ||
       off+n>slot->size || (more?off+n>=slot->size:off+n!=slot->size)){
        slot->next=0;access_dropped++;return 1;
    }
    memcpy(slot->data+off,u,n);
    slot->next=off+n;
    if(!more){slot->next=0;forward(dst,slot->data,slot->size,0);}
    return 1;
}
