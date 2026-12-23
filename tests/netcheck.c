/* SPDX-License-Identifier: GPL-2.0-or-later
 * Exercise the podule ABI in emulated RAM and two local-only echo peers.
 * No external DNS queries, servers or guest OS required. */
#include "platform.h"
#include "mem.h"
#include "net.h"
#include "hostfs.h"
#include "podules.h"
#include "guest_subnet.h"
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <arpa/inet.h>
#ifdef __riscos__
#include <unixlib/local.h>
int __riscosify_control=__RISCOSIFY_NO_PROCESS;
#endif
void trace_line(const char *s){fputs(s,stdout);fflush(stdout);}
void report_error(const char *s){fprintf(stderr,"%s\n",s);}
#define CHECK(x) do{if(!(x))fatal("NAT test line %d errno=%d tx=%u rx=%u drops=%u errors=%u\n",__LINE__,errno,net_tx,net_rx,net_drops,net_errors);}while(0)
static uint32_t MAC=0x10001000,TX=0x10002000,RX=0x10003000,HDR=0x10004000,ERR=0x10005000;
static uint8_t packet[1500];
static uint32_t ip;
static void w16(uint8_t *p,unsigned n){p[0]=n>>8;p[1]=n;}
static void w32(uint8_t *p,uint32_t n){w16(p,n>>16);w16(p+2,n);}
static unsigned r16(const uint8_t *p){return p[0]*256u+p[1];}
static uint32_t r32(const uint8_t *p){return (r16(p)<<16)|r16(p+2);}
static unsigned sum(const uint8_t *p,int len,unsigned n){
    for(;len>1;p+=2,len-=2)n+=r16(p);
    if(len)n+=p[0]<<8;
    while(n>>16)n=(n&65535)+(n>>16);
    return 65535-n;
}
static void send_frame(unsigned n,unsigned type){
    uint32_t r[]={0,ERR,TX,MAC,0,type};
    mem_write32(TX,0);mem_write32(TX+8,64);mem_write32(TX+12,n);
    for(unsigned i=0;i<n;i++)mem_write8(TX+64+i,packet[i]);
    net_swi(r);CHECK(r[0]==0);
}
static unsigned get_frame(unsigned type){
    for(int i=0;i<200;i++){
        net_poll();
        if(!(podules_read8(0,PODULE_IO_TYPE_IOC,0)&1)){usleep(5000);continue;}
        uint32_t ack[]={3,ERR,0},r[]={1,ERR,RX,HDR};
        net_swi(ack);
        mem_write32(RX+16,64);mem_write32(RX+20,sizeof packet);
        net_swi(r);
        CHECK(!r[0] && r[1] && mem_read32(HDR+24)==type);
        unsigned n=mem_read32(RX+12);
        CHECK(n<=sizeof packet);
        for(unsigned j=0;j<n;j++)packet[j]=mem_read8(RX+64+j);
        return n;
    }
    CHECK(0);return 0;
}
static void ipv4(unsigned len,unsigned protocol,uint32_t from,uint32_t to){
    memset(packet,0,sizeof packet);
    packet[0]=0x45;w16(packet+2,len);packet[8]=64;packet[9]=protocol;
    w32(packet+12,from);w32(packet+16,to);
    w16(packet+10,sum(packet,20,0));
}
static void dhcp(int request){
    ipv4(328,17,0,0xffffffff);
    w16(packet+20,68);w16(packet+22,67);w16(packet+24,308);
    uint8_t *b=packet+28;
    b[0]=1;b[1]=1;b[2]=6;w32(b+4,1234);
    memcpy(b+28,net_mac,6);w32(b+236,0x63825363);
    b[240]=53;b[241]=1;b[242]=request?3:1;
    if(request){b[243]=50;b[244]=4;w32(b+245,ip);b[249]=255;}
    else b[243]=255;
    send_frame(328,0x800);
    CHECK(get_frame(0x800)>=289);
    CHECK(b[0]==2 && r32(b+16)==ip && b[242]==(request?5:2));
    CHECK(r32(b+251)==GUEST_NET_MASK && r32(b+257)==GUEST_NET_GATEWAY &&
          r32(b+263)==GUEST_NET_DNS);
}
static int local_server(int type,unsigned *port,unsigned requested){
    int fd=socket(AF_INET,type,0);
    CHECK(fd>=0 && fd<FD_SETSIZE);
    struct sockaddr_in addr;
    memset(&addr,0,sizeof addr);addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    addr.sin_port=htons(requested);
    socklen_t len=sizeof addr;
    CHECK(!bind(fd,(struct sockaddr *)&addr,len));
    CHECK(!getsockname(fd,(struct sockaddr *)&addr,&len));
    *port=ntohs(addr.sin_port);
    if(type==SOCK_STREAM)CHECK(!listen(fd,1));
    return fd;
}
static void readable(int fd){
    for(int i=0;i<100;i++){
        net_poll();
        fd_set set;FD_ZERO(&set);FD_SET(fd,&set);
        struct timeval tv={0,10000};
        if(select(fd+1,&set,NULL,NULL,&tv)>0)return;
    }
    CHECK(0);
}
static void udp_echo(void){
    unsigned port;
    int fd=local_server(SOCK_DGRAM,&port,0);
    ipv4(32,17,ip,GUEST_NET_GATEWAY);
    w16(packet+20,2999);w16(packet+22,port);w16(packet+24,12);
    memcpy(packet+28,"ping",4);
    send_frame(32,0x800);
    readable(fd);
    struct sockaddr_in peer;
    socklen_t len=sizeof peer;
    char data[16];
    CHECK(recvfrom(fd,data,sizeof data,0,(struct sockaddr *)&peer,&len)==4 && !memcmp(data,"ping",4));
    CHECK(sendto(fd,"pong",4,0,(struct sockaddr *)&peer,len)==4);
    CHECK(get_frame(0x800)==32 && !memcmp(packet+28,"pong",4));
    close(fd);puts("PASS UDP echo");
}
/* Only run this in a disposable host with a loopback resolver configured. */
static void dns_test(void){
    extern int get_dns_addr(struct in_addr *);
    struct in_addr dns;
    CHECK(!get_dns_addr(&dns) && ntohl(dns.s_addr)==INADDR_LOOPBACK);
    unsigned port;
    int fd=local_server(SOCK_DGRAM,&port,53);
    static const uint8_t q[]={0x51,0x34,1,0,0,1,0,0,0,0,0,0,4,'t','e','s','t',0,0,1,0,1};
    ipv4(28+sizeof q,17,ip,GUEST_NET_DNS);
    w16(packet+20,3001);w16(packet+22,port);w16(packet+24,8+sizeof q);
    memcpy(packet+28,q,sizeof q);send_frame(28+sizeof q,0x800);
    readable(fd);
    struct sockaddr_in peer;
    socklen_t len=sizeof peer;
    uint8_t reply[64];
    CHECK(recvfrom(fd,reply,sizeof reply,0,(struct sockaddr *)&peer,&len)==sizeof q);
    CHECK(!memcmp(reply,q,sizeof q));
    reply[2]=0x81;reply[3]=0x83; /* NXDOMAIN */
    CHECK(sendto(fd,reply,sizeof q,0,(struct sockaddr *)&peer,len)==sizeof q);
    /* Closing the previous echo peer may also queue TCP ACK/FIN frames. */
    unsigned n=get_frame(0x800);
    for(unsigned i=0;packet[9]==6 && i<3;i++){
        CHECK(n>=40 && r16(packet+22)==3000);
        puts("Received pending TCP close during DNS test");
        n=get_frame(0x800);
    }
    CHECK(packet[9]==17 && n==28+sizeof q && !memcmp(packet+28,reply,sizeof q));
    CHECK(r32(packet+12)==GUEST_NET_DNS && r16(packet+20)==53);
    close(fd);puts("PASS local DNS relay");
}
static void tcp(unsigned port,unsigned ack,int flags,const char *data){
    unsigned n=strlen(data);
    ipv4(40+n,6,ip,GUEST_NET_GATEWAY);
    w16(packet+20,3000);w16(packet+22,port);
    w32(packet+24,flags==2?100:101);w32(packet+28,ack);
    packet[32]=0x50;packet[33]=flags;w16(packet+34,8192);
    memcpy(packet+40,data,n);
    w16(packet+36,sum(packet+12,28+n,6+20+n));
    send_frame(40+n,0x800);
}
static void tcp_echo(void){
    unsigned port;
    int fd=local_server(SOCK_STREAM,&port,0);
    tcp(port,0,2,"");
    CHECK(get_frame(0x800)>=40 && (packet[33]&0x12)==0x12);
    unsigned seq=r32(packet+24)+1;
    readable(fd);
    int client=accept(fd,NULL,NULL);
    CHECK(client>=0 && client<FD_SETSIZE);
    tcp(port,seq,16,"");
    tcp(port,seq,24,"ping");
    readable(client);
    char data[16];
    CHECK(recv(client,data,sizeof data,0)==4 && !memcmp(data,"ping",4));
    CHECK(send(client,"pong",4,0)==4);
    int ok=0;
    for(int i=0;i<3 && !ok;i++){
        unsigned n=get_frame(0x800),start=20+4*(packet[32]>>4);
        ok=n==start+4 && !memcmp(packet+start,"pong",4);
    }
    CHECK(ok);close(client);close(fd);puts("PASS TCP echo");
}
#ifdef ACCESS_LOOP_TEST
#include "accesscheck.c"
#endif
int main(int argc,char **argv){
    if(argc<2)return 2;
    hostfs_skip=1;
    config.network_type=NetworkType_NAT;
    int high=argc>2 && !strcmp(argv[2],"256");
    if(high){
        MAC=0x1ffffffa;TX=0x1bffffc0;RX=0x17ffffc0;HDR=0x1ffff000;ERR=0x18005000;
    }
    start_machine(argv[1],NULL,high?256:16,Model_RPCSA110,30,high?8:2);
    CHECK(podules_read8(0,PODULE_IO_TYPE_EASI,12)==3);
    uint32_t readmac[]={4,ERR,MAC},reg[]={2,ERR,1};
    net_swi(readmac);net_swi(reg);ip=net_address();
    CHECK(net_registered && !readmac[0]);
    for(unsigned i=0;i<6;i++){CHECK(mem_read8(MAC+i)==net_mac[i]);mem_write8(MAC+i,255);}
    dhcp(0);dhcp(1);
    memset(packet,0,sizeof packet);w16(packet,1);w16(packet+2,0x800);
    packet[4]=6;packet[5]=4;w16(packet+6,1);
    memcpy(packet+8,net_mac,6);w32(packet+14,ip);w32(packet+24,GUEST_NET_GATEWAY);
    send_frame(28,0x806);CHECK(get_frame(0x806)>=28 && r16(packet+6)==2);
    puts("PASS EtherRPCEm MAC, IRQ, DHCP lease, gateway, DNS option, ARP");
    fflush(stdout);
#ifdef ACCESS_LOOP_TEST
    check_access();
    fflush(stdout);
#endif
    udp_echo();fflush(stdout);tcp_echo();fflush(stdout);
    if(argc>=3 && !strcmp(argv[argc-1],"localdns"))dns_test();
    CHECK(!net_errors && !net_drops);
    ipv4(32,17,ip,GUEST_NET_DNS);
    w16(packet+20,3001);w16(packet+22,80);w16(packet+24,12);
    send_frame(32,0x800);
    ipv4(32,17,ip,GUEST_NET_BROADCAST);
    w16(packet+20,3001);w16(packet+22,80);w16(packet+24,12);
    send_frame(32,0x800);
    CHECK(net_drops==2);
    uint32_t bad[]={0,ERR,TX,MAC,0,0x800};
    mem_write32(TX,TX);mem_write32(TX+12,0);
    net_swi(bad);CHECK(bad[0]==ERR);
    bad[0]=0;mem_write32(TX+12,UINT32_MAX);
    net_swi(bad);CHECK(bad[0]==ERR);
    uint32_t invalid[]={4,ERR,high?0x1ffffffbu:0x17fffffbu};
    net_swi(invalid);CHECK(invalid[0]==ERR);
    if(high)puts("PASS NAT upper SIMM and boundary checks");
    resetrpc();CHECK(!net_registered);
    net_close();puts("PASS bounded requests and NAT reset");
    return 0;
}
