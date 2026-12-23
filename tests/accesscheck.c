/* SPDX-License-Identifier: GPL-2.0-or-later
 * Included in netcheck.c only for the disposable loopback diagnostic.
 * Never bind a non-loopback address or send a real LAN announcement. */
#include "access.h"
enum { HELPER=49281, LINKPORT=49280, TEST_HOST=0x7f000001, TEST_LAN=0x7f000003 };
static int local_port(unsigned port,uint32_t where){
    int fd=socket(AF_INET,SOCK_DGRAM,0);
    CHECK(fd>=0 && fd<FD_SETSIZE);
    struct sockaddr_in a;
    memset(&a,0,sizeof a);a.sin_family=AF_INET;
    a.sin_addr.s_addr=htonl(where);a.sin_port=htons(port);
    CHECK(!bind(fd,(struct sockaddr *)&a,sizeof a));
    return fd;
}
static uint8_t wire_test[65536],udp_test[65515];
static void access_packet(unsigned port,unsigned n,uint32_t dst){
    w16(udp_test,port);w16(udp_test+2,port);w16(udp_test+4,n+8);w16(udp_test+6,0);
    for(unsigned j=0;j<n;j++)udp_test[8+j]=(j*31+port)&255;
    for(unsigned off=0;off<n+8;off+=1480){
        unsigned part=n+8-off;
        if(part>1480)part=1480;
        ipv4(20+part,17,ip,dst);
        w16(packet+4,77);
        w16(packet+6,off/8+(off+part<n+8?0x2000:0));
        w16(packet+10,0);w16(packet+10,sum(packet,20,0));
        memcpy(packet+20,udp_test+off,part);
        send_frame(20+part,0x800);
    }
}
static void access_roundtrip(int fd,unsigned port,unsigned n,uint32_t src){
    int broad=port==32770;
    access_packet(port,n,broad?GUEST_NET_BROADCAST:src);
    readable(fd);
    struct sockaddr_in a;
    socklen_t alen=sizeof a;
    CHECK(recvfrom(fd,wire_test,sizeof wire_test,0,(struct sockaddr *)&a,&alen)==(int)n+12);
    CHECK(ntohs(a.sin_port)==LINKPORT && !memcmp(wire_test,"SFS1",4));
    CHECK(r32(wire_test+4)==(broad?UINT32_MAX:src));
    CHECK(r16(wire_test+8)==port && r16(wire_test+10)==port);
    CHECK(!memcmp(wire_test+12,udp_test+8,n));
    w32(wire_test+4,src);
    CHECK(sendto(fd,wire_test,n+12,0,(struct sockaddr *)&a,alen)==(int)n+12);
    unsigned id=0;
    for(unsigned off=0;off<n+8;off+=1480){
        unsigned got=get_frame(0x800);
        if(!off)id=r16(packet+4);
        CHECK(r16(packet+4)==id && r32(packet+12)==src);
        CHECK(r32(packet+16)==(broad?GUEST_NET_BROADCAST:ip));
        CHECK(!sum(packet,20,0) && got==r16(packet+2) && got>20 && got<=1500);
        CHECK(r16(packet+6)==off/8+(off+got-20<n+8?8192:0));
        CHECK(!memcmp(packet+20,udp_test+off,got-20));
    }
}
static void check_access(void){
    int fd=local_port(HELPER,TEST_HOST);
    net_share=1;
    strcpy(net_peer,"127.0.0.2");
    CHECK(!access_start(ip));
    readable(fd);
    struct sockaddr_in a;
    socklen_t alen=sizeof a;
    CHECK(recvfrom(fd,wire_test,sizeof wire_test,0,(struct sockaddr *)&a,&alen)==12);
    CHECK(!memcmp(wire_test,"SFS1",4));
    CHECK(sendto(fd,wire_test,12,0,(struct sockaddr *)&a,alen)==12);
    access_roundtrip(fd,32770,28,TEST_LAN);
    access_roundtrip(fd,32771,128,TEST_HOST);
    access_roundtrip(fd,49171,9000,TEST_HOST);
#ifndef __riscos__
    access_roundtrip(fd,49171,65495,TEST_LAN);
#endif
    CHECK(access_sent==access_received && access_sent>=3 && !access_dropped);
    CHECK(!strcmp(access_status()," ShareFS relay"));
    puts("PASS Access discovery, management, host peer, fragmented ShareFS file data");
    unsigned sent=access_sent;
    access_packet(49171,32,0x0a010203);
    CHECK(access_sent==sent && access_dropped==1);
    access_stop();close(fd);
    strcpy(net_peer,"127.0.0.1");
    CHECK(access_start(ip));
    net_peer[0]=0;
    int lock=local_port(32771,TEST_HOST);
    CHECK(access_start(ip));
    close(lock);
    CHECK(!access_start(ip) && !strcmp(access_status()," ShareFS LAN"));
#ifndef __riscos__
    int peer=local_port(49171,TEST_LAN);
    access_packet(49171,9000,TEST_LAN);
    readable(peer);
    alen=sizeof a;
    CHECK(recvfrom(peer,wire_test,sizeof wire_test,0,(struct sockaddr *)&a,&alen)==9000);
    CHECK(ntohs(a.sin_port)==49171 && !memcmp(wire_test,udp_test+8,9000));
    CHECK(sendto(peer,wire_test,24,0,(struct sockaddr *)&a,alen)==24);
    CHECK(get_frame(0x800)==52 && r32(packet+12)==TEST_LAN && !memcmp(packet+28,wire_test,24));
    close(peer);
    puts("PASS direct peer source port, file data and response");
#endif
    access_stop();net_share=0;
    int probe=local_port(32770,TEST_HOST);close(probe);
    puts("PASS Access scope, busy port fallback and cleanup");
}
