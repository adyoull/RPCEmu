/* SPDX-License-Identifier: GPL-2.0-or-later
 * Fixed-origin RISC OS Open downloader. No redirects, plaintext fallback
 * or credentials. The host's AcornSSL module does the TLS: it checks the
 * certificate chain against its own list of authorities, the dates and the
 * server name. This file never sees the certificate, only the outcome. */
#include "os5.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#ifdef __riscos__
#include <kernel.h>
#include <swis.h>
/* UnixLib: the Internet module's handle for one of its descriptors. */
extern int __get_ro_socket(int);
#else
/* tests/os5https.c stands in for RISC OS on the build machine. */
#include "os5https_host.h"
#endif
#ifndef SERVER
#define SERVER "www.riscosopen.org"
#define PORT 443
#endif
#define EXCESS (512u*1024)
#define PIECE 16384            /* one TLS record is the most Recv can give */
#define LIMIT 2000u            /* centiseconds without progress */
/* GCCSDK's swis.h has no AcornSSL names. */
enum {
    SSL_Ioctl=0x50f81,SSL_Close=0x50f84,SSL_Recv=0x50f87,SSL_CreateSession=0x50f88,
    SSL_Setsockopt=0x50f8b,SSL_Version=0x50f8d,SSL_Send=0x50f8f,
    SSL_LEVEL=0xffff,SSL_HOSTNAME=0x11e0,SSL_PROMPTTIME=0x11e1,
    SSL_FIONBIO=(int)0x8004667e,SSL_PEEK=2
};
/* The module reports socket conditions as Internet errors, &20E00+errno. */
enum {E_INTR=0x20e04,E_WOULDBLOCK=0x20e23,E_INPROGRESS=0x20e24,E_NOTCONN=0x20e39};
enum {READ5=-1,WRITE5=-2,BUSY5=-3,FAIL5=-4};
#define AGAIN(x) ((x)<0 && (x)!=FAIL5)
typedef struct {int fd,ssl;} Client5;
static unsigned now5(void){return (unsigned)_swi(OS_ReadMonotonicTime,_RETURN(0));}
/* Load the module only when the installer is used. Nothing else in RPCEmu
 * needs it, so !Run stays the same on a host without it. */
static int module5(void){
    int version;
    return !_swix(SSL_Version,_OUT(0),&version) ||
           (!_swix(OS_CLI,_IN(0),"RMLoad System:Modules.Network.URL.AcornSSL") &&
            !_swix(SSL_Version,_OUT(0),&version));
}
static void issue5(Install5 *j,const char *what,const _kernel_oserror *e){
    if(!j->error[0])snprintf(j->error,sizeof j->error,"%s: %.160s",what,e->errmess);
}
/* Recv or Send. A new session answers "not connected" until the module has
 * finished the handshake in the background, which also means try again. */
static int io5(Install5 *j,Client5 *c,int swi,const void *buf,int len,int flags){
    int n=0;
    const _kernel_oserror *e=_swix(swi,_INR(0,3)|_OUT(0),c->ssl,buf,len,flags,&n);
    if(!e)return n;
    if(e->errnum==E_WOULDBLOCK)return swi==SSL_Send?WRITE5:READ5;
    if(e->errnum==E_NOTCONN || e->errnum==E_INPROGRESS || e->errnum==E_INTR)return BUSY5;
    issue5(j,"HTTPS",e);
    return FAIL5;
}
static int session5(Install5 *j,Client5 *c){
    int one=1,none=0;
    const char *name=SERVER;
    const _kernel_oserror *e=_swix(SSL_CreateSession,_INR(0,2)|_OUT(0),__get_ro_socket(c->fd),0,0,&c->ssl);
    if(e){c->ssl=0;issue5(j,"AcornSSL",e);return 0;}
    /* R3 is the name itself, although R4 is the size of a pointer. Without
     * the name the module would accept any site's certificate, so insist. */
    if((e=_swix(SSL_Setsockopt,_INR(0,4),c->ssl,SSL_LEVEL,SSL_HOSTNAME,name,4))!=0 ||
       (e=_swix(SSL_Ioctl,_INR(0,2),c->ssl,SSL_FIONBIO,&one))!=0){
        issue5(j,"AcornSSL",e);return 0;
    }
    /* Do not start the handshake unless prompt suppression is confirmed.
     * AcornSSL still owns the host's existing trust decisions. */
    if((e=_swix(SSL_Setsockopt,_INR(0,4),c->ssl,SSL_LEVEL,SSL_PROMPTTIME,&none,4))!=0){
        issue5(j,"Cannot disable certificate prompts. Check AcornSSL",e);
        return 0;
    }
    return 1;
}
static int wait5(Install5 *j,Client5 *c,int result,unsigned start){
    for(;;){
        if(!j->progress(NULL,0,0)){strcpy(j->error,"Installation cancelled.");return 0;}
        if(now5()-start>=LIMIT){strcpy(j->error,"Timed out contacting RISC OS Open.");return 0;}
        fd_set fds;
        FD_ZERO(&fds);FD_SET(c->fd,&fds);
        struct timeval delay={0,50000};
        int wr=result==WRITE5;
        int n=select(c->fd+1,wr?NULL:&fds,wr?&fds:NULL,NULL,&delay);
        /* The module reads the socket itself during the handshake, so ask it
         * again after each delay instead of relying on select there. */
        if(n>0 || (!n && c->ssl))return 1;
        if(n<0 && errno!=EINTR)return 0;
    }
}
static int connect5(Install5 *j,Client5 *c){
    struct hostent *host=gethostbyname(SERVER);
    if(!host || host->h_addrtype!=AF_INET || host->h_length!=4 || !host->h_addr_list[0]){
        strcpy(j->error,"The host could not resolve www.riscosopen.org. Check Internet and DNS.");return 0;
    }
    struct sockaddr_in addr;
    memset(&addr,0,sizeof addr);
    addr.sin_family=AF_INET;addr.sin_port=htons(PORT);
    memcpy(&addr.sin_addr,host->h_addr_list[0],4);
    c->fd=socket(AF_INET,SOCK_STREAM,0);
    if(c->fd<0 || c->fd>=FD_SETSIZE || fcntl(c->fd,F_SETFL,O_NONBLOCK)<0)return 0;
    if(!connect(c->fd,(struct sockaddr *)&addr,sizeof addr))return 1;
    if(errno!=EINPROGRESS && errno!=EWOULDBLOCK)return 0;
    if(!wait5(j,c,WRITE5,now5()))return 0;
    int error=0;
    socklen_t size=sizeof error;
    return !getsockopt(c->fd,SOL_SOCKET,SO_ERROR,&error,&size) && !error;
}
static int chunk5(Byte5 *body,size_t n,size_t limit,size_t *length){
    size_t in=0,out=0;
    while(in<n){
        size_t count=0,begin=in;
        while(in<n && body[in]!='\r'){
            int ch=body[in++];
            if(ch>='0' && ch<='9')ch-='0';
            else if(ch>='a' && ch<='f')ch=ch-'a'+10;
            else if(ch>='A' && ch<='F')ch=ch-'A'+10;
            else return 0;
            if(in-begin>8 || count>limit/16)return 0;
            count=count*16+ch;
        }
        if(begin==in || n-in<4 || memcmp(body+in,"\r\n",2))return 0;
        in+=2;
        if(count>n-in-2 || count>limit-out || memcmp(body+in+count,"\r\n",2))return 0;
        if(!count){*length=out;return in+2==n;}
        memmove(body+out,body+in,count);out+=count;in+=count+2;
    }
    return 0;
}
/* The module reports an orderly TLS close and a cut connection alike, so a
 * reply that gives neither its length nor chunks cannot be trusted. */
static int http5(Byte5 *buf,size_t n,size_t limit,size_t *length){
    char *p=(char *)buf,*end=strstr(p,"\r\n\r\n");
    if(!end || end-p>16384 || (strncmp(p,"HTTP/1.1 200 ",13) && strncmp(p,"HTTP/1.0 200 ",13)))return 0;
    size_t bytes=n-(end+4-p),declared=0;
    int chunked=0,known=0;
    while(p<end){
        p=strstr(p,"\r\n")+2;
        if(p>=end)break;
        if(!strncasecmp(p,"Content-Length:",15)){
            char *next;
            declared=strtoul(p+15,&next,10);
            if(known || next==p+15 || next>end || strncmp(next,"\r\n",2))return 0;
            known=1;
        }else if(!strncasecmp(p,"Transfer-Encoding:",18)){
            if(chunked || strncasecmp(p+18," chunked\r\n",10))return 0;
            chunked=1;
        }else if(!strncasecmp(p,"Content-Encoding:",17) && strncasecmp(p+17," identity\r\n",11))return 0;
    }
    Byte5 *body=(Byte5 *)end+4;
    if(chunked){
        if(known || !chunk5(body,bytes,limit,&bytes))return 0;
    }else if(!known || declared!=bytes || bytes>limit)return 0;
    if(!bytes)return 0;
    memmove(buf,body,bytes);buf[bytes]=0;*length=bytes;
    return 1;
}
Byte5 *os5_get(Install5 *j,const char *path,size_t limit,size_t *length){
    Client5 client={-1,0},*c=&client;
    *length=0;
    Byte5 *buf=NULL;
    int ok=0,res;
    const char *why="Installation cancelled.";
    const char *phase=strstr(path,"HardDisc4")?"Downloading HardDisc4":
                      strstr(path,".zip")?"Downloading the ROM":"Checking RISC OS Open";
    if(!j->progress(phase,0,0))goto finish;
    why="This needs the AcornSSL module on the host. It is in !System from RISC OS 5.28.";
    if(!module5())goto finish;
    why="Cannot connect to RISC OS Open. Check the host network.";
    if(!connect5(j,c))goto finish;
    why="Could not start HTTPS.";
    if(!session5(j,c))goto finish;
    char request[384];
    int size=snprintf(request,sizeof request,"GET %s HTTP/1.1\r\nHost: " SERVER "\r\nUser-Agent: RPCEmu-RISCOS\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",path);
    why="Could not request the download.";
    if(size<1 || (size_t)size>=sizeof request)goto finish;
    /* A one byte peek drives the handshake. "Would block" means it is over
     * and the server is waiting for the request. */
    unsigned start=now5();
    char peek;
    while((res=io5(j,c,SSL_Recv,&peek,1,SSL_PEEK))==BUSY5)
        if(!wait5(j,c,res,start))goto finish;
    if(res!=READ5){
        why="HTTPS connection closed during verification.";
        goto finish;
    }
    for(int sent=0;sent<size;){
        res=io5(j,c,SSL_Send,request+sent,size-sent,0);
        if(res>0)sent+=res;
        else if(!AGAIN(res) || !wait5(j,c,res,start))goto finish;
    }
    why="Insufficient memory for the download.";
    buf=malloc(limit+EXCESS+1);
    if(!buf)goto finish;
    size_t n=0;
    why="Download interrupted or too large.";
    start=now5();
    for(;;){
        if(n>=limit+EXCESS)goto finish;
        size_t room=limit+EXCESS-n;
        res=io5(j,c,SSL_Recv,buf+n,room<PIECE?room:PIECE,0);
        if(!res)break;
        if(AGAIN(res)){if(!wait5(j,c,res,start))goto finish;continue;}
        if(res<0)goto finish;
        n+=res;start=now5();
        if(!j->progress(phase,n,0)){why="Installation cancelled.";goto finish;}
    }
    buf[n]=0;
    why="Incomplete or unexpected response from RISC OS Open.";
    ok=http5(buf,n,limit,length);
finish:
    /* Closing the session leaves the socket open, so close that as well. */
    if(c->ssl)_swix(SSL_Close,_IN(0),c->ssl);
    if(c->fd>=0)close(c->fd);
    if(!ok){
        free(buf);buf=NULL;
        if(!j->error[0])snprintf(j->error,sizeof j->error,"%s",why);
    }
    return buf;
}
