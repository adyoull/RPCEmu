/* SPDX-License-Identifier: GPL-2.0-or-later
 * Fixed-origin RISC OS Open downloader. No redirects, plaintext fallback
 * or credentials. Use the host CA bundle and verify time and DNS name. */
#include "os5.h"
#include <mbedtls/ssl.h>
#include <mbedtls/error.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/net_sockets.h>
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
mbedtls_ms_time_t mbedtls_ms_time(void){
    return (mbedtls_ms_time_t)(unsigned)_swi(OS_ReadMonotonicTime,_RETURN(0))*10;
}
#endif
#define SERVER "www.riscosopen.org"
#define EXCESS (512u*1024)
#define AGAIN(x) ((x)==MBEDTLS_ERR_SSL_WANT_READ || (x)==MBEDTLS_ERR_SSL_WANT_WRITE)
typedef struct {
    int fd,io_error;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt roots;
    mbedtls_ctr_drbg_context rng;
} Client5;
static int seed5(void *ctx,Byte5 *out,size_t n){
    (void)ctx;
#ifdef __riscos__
    while(n){
        unsigned x;
        if(_swix(CryptRandom_Word,_OUT(0),&x))return -1;
        size_t take=n<4?n:4;
        memcpy(out,&x,take);out+=take;n-=take;
    }
    return 0;
#else
    FILE *f=fopen("/dev/urandom","rb");
    if(!f)return -1;
    int ok=fread(out,1,n,f)==n;
    fclose(f);return ok?0:-1;
#endif
}
/* Read the native name literally. UnixLib path translation and ImageFS
 * aliases are unnecessary here. Bound reads even if a bundle changes. */
static int trust5(Client5 *c,Install5 *j){
    size_t n=0;
    Byte5 *pem=malloc(EXCESS+1);
    if(!pem){strcpy(j->error,"Insufficient memory for the host certificate bundle.");return 0;}
#ifdef __riscos__
    const char *paths[]={"<CaCertificates$Dir>.ca-certificates/crt",
                         "Boot:Resources.!CaCertificates.ca-certificates/crt"};
    int h=0;
    for(unsigned i=0;i<sizeof paths/sizeof *paths;i++){
        if(!_swix(OS_Find,_INR(0,1)|_OUT(0),0x4f,paths[i],&h) && h)break;
        h=0;
    }
    if(!h){free(pem);strcpy(j->error,"Cannot open ca-certificates/crt. Run !CaCertificates on the host.");return 0;}
    unsigned left=0;
    int ok=!_swix(OS_Args,_INR(0,1)|_OUT(2),2,h,&n) && n && n<=EXCESS &&
           !_swix(OS_GBPB,_INR(0,4)|_OUT(3),3,h,pem,n,0,&left) && !left;
    _swix(OS_Find,_INR(0,1),0,h);
#else
    FILE *f=fopen("/etc/ssl/certs/ca-certificates.crt","rb");
    if(f)n=fread(pem,1,EXCESS+1,f);
    int ok=f && n && n<=EXCESS && !ferror(f);
    if(f)fclose(f);
#endif
    if(!ok){
        snprintf(j->error,sizeof j->error,"Cannot read host certificate bundle (%u bytes).",(unsigned)n);
        free(pem);return 0;
    }
    pem[n]=0;
    int result=mbedtls_x509_crt_parse(&c->roots,pem,n+1);
    free(pem);
    if(result<0 || !c->roots.raw.p){
        snprintf(j->error,sizeof j->error,"No usable CA certificates in %u bytes (TLS %d).",(unsigned)n,result);return 0;
    }
    return 1;
}
static void tls_issue(Install5 *j,Client5 *c,int result){
    if(j->error[0])return;
    uint32_t flags=mbedtls_ssl_get_verify_result(&c->ssl);
    if(flags && flags!=UINT32_MAX){
        char what[150]={0};
        mbedtls_x509_crt_verify_info(what,sizeof what,"",flags);
        what[strcspn(what,"\r\n")]=0;
        snprintf(j->error,sizeof j->error,"Certificate check &%08X. %.145s",(unsigned)flags,what);
    }else{
        char what[120];
        mbedtls_strerror(result,what,sizeof what);
        snprintf(j->error,sizeof j->error,"HTTPS handshake %d. %.118s (socket %d)",result,what,c->io_error);
    }
}
static int temporary5(void){return errno==EWOULDBLOCK || errno==EAGAIN || errno==EINTR;}
static int read5(void *p,Byte5 *buf,size_t len){
    int n=recv(((Client5 *)p)->fd,buf,len,0);
    if(n<0 && !temporary5())((Client5 *)p)->io_error=errno;
    return n>=0?n:temporary5()?MBEDTLS_ERR_SSL_WANT_READ:MBEDTLS_ERR_NET_RECV_FAILED;
}
static int send5(void *p,const Byte5 *buf,size_t len){
    int n=send(((Client5 *)p)->fd,buf,len,0);
    if(n<0 && !temporary5())((Client5 *)p)->io_error=errno;
    return n>=0?n:temporary5()?MBEDTLS_ERR_SSL_WANT_WRITE:MBEDTLS_ERR_NET_SEND_FAILED;
}
static int wait5(Install5 *j,Client5 *c,int result,mbedtls_ms_time_t start){
    for(;;){
        if(!j->progress(NULL,0,0)){strcpy(j->error,"Installation cancelled.");return 0;}
        if(mbedtls_ms_time()-start>=20000){strcpy(j->error,"Timed out contacting RISC OS Open.");return 0;}
        fd_set fds;
        FD_ZERO(&fds);FD_SET(c->fd,&fds);
        struct timeval delay={0,50000};
        int wr=result==MBEDTLS_ERR_SSL_WANT_WRITE;
        int n=select(c->fd+1,wr?NULL:&fds,wr?&fds:NULL,NULL,&delay);
        if(n>0)return 1;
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
    addr.sin_family=AF_INET;addr.sin_port=htons(443);
    memcpy(&addr.sin_addr,host->h_addr_list[0],4);
    c->fd=socket(AF_INET,SOCK_STREAM,0);
    if(c->fd<0 || c->fd>=FD_SETSIZE || fcntl(c->fd,F_SETFL,O_NONBLOCK)<0)return 0;
    if(!connect(c->fd,(struct sockaddr *)&addr,sizeof addr))return 1;
    if(errno!=EINPROGRESS && errno!=EWOULDBLOCK)return 0;
    if(!wait5(j,c,MBEDTLS_ERR_SSL_WANT_WRITE,mbedtls_ms_time()))return 0;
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
static int http5(Byte5 *buf,size_t n,size_t limit,size_t *length,int closed){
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
    }else if((known?declared!=bytes:!closed) || bytes>limit)return 0;
    if(!bytes)return 0;
    memmove(buf,body,bytes);buf[bytes]=0;*length=bytes;
    return 1;
}
Byte5 *os5_get(Install5 *j,const char *path,size_t limit,size_t *length){
    Client5 *c=calloc(1,sizeof *c);
    Byte5 *buf=NULL;
    int ok=0,res=0;
    const char *why="Insufficient memory for HTTPS.";
    const char *phase=strstr(path,"HardDisc4")?"Downloading HardDisc4":
                      strstr(path,".zip")?"Downloading the ROM":"Checking RISC OS Open";
    if(!c){strcpy(j->error,why);return NULL;}
    c->fd=-1;
    mbedtls_ssl_init(&c->ssl);mbedtls_ssl_config_init(&c->conf);
    mbedtls_ctr_drbg_init(&c->rng);mbedtls_x509_crt_init(&c->roots);
    if(!j->progress(phase,0,0)){why="Installation cancelled.";goto finish;}
    why="Cannot load the host !CaCertificates bundle.";
    if(!trust5(c,j))goto finish;
    why="Cannot initialise HTTPS. Check CryptRandom.";
    if(mbedtls_ctr_drbg_seed(&c->rng,seed5,NULL,(const Byte5 *)"RPCEmu OS5",10) ||
       mbedtls_ssl_config_defaults(&c->conf,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT))goto finish;
#ifdef __riscos__
    /* The Pi build of Mbed TLS 3.6.8 returns -1 negotiating the default
     * handshake with ROOL. TLS 1.2 works with the same CA chain and name. */
    mbedtls_ssl_conf_max_tls_version(&c->conf,MBEDTLS_SSL_VERSION_TLS1_2);
#endif
    mbedtls_ssl_conf_rng(&c->conf,mbedtls_ctr_drbg_random,&c->rng);
    mbedtls_ssl_conf_authmode(&c->conf,MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&c->conf,&c->roots,NULL);
    if(mbedtls_ssl_setup(&c->ssl,&c->conf) || mbedtls_ssl_set_hostname(&c->ssl,SERVER))goto finish;
    why="Cannot connect to RISC OS Open. Check the host network.";
    if(!connect5(j,c))goto finish;
    mbedtls_ssl_set_bio(&c->ssl,c,send5,read5,NULL);
    why="HTTPS handshake failed.";
    mbedtls_ms_time_t start=mbedtls_ms_time();
    while((res=mbedtls_ssl_handshake(&c->ssl))!=0){
        if(!AGAIN(res)){tls_issue(j,c,res);goto finish;}
        if(!wait5(j,c,res,start)){why="Socket error while waiting for HTTPS.";goto finish;}
    }
    if(mbedtls_ssl_get_verify_result(&c->ssl)){tls_issue(j,c,0);goto finish;}
    char request[384];
    int size=snprintf(request,sizeof request,"GET %s HTTP/1.1\r\nHost: " SERVER "\r\nUser-Agent: RPCEmu-RISCOS\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",path);
    why="Could not request the download.";
    if(size<1 || (size_t)size>=sizeof request)goto finish;
    for(int sent=0;sent<size;){
        res=mbedtls_ssl_write(&c->ssl,(Byte5 *)request+sent,size-sent);
        if(res>0)sent+=res;
        else if(!AGAIN(res) || !wait5(j,c,res,start))goto finish;
    }
    why="Insufficient memory for the download.";
    buf=malloc(limit+EXCESS+1);
    if(!buf)goto finish;
    size_t n=0;
    int closed=0;
    why="Download interrupted or too large.";
    start=mbedtls_ms_time();
    for(;;){
        if(n>=limit+EXCESS)goto finish;
        res=mbedtls_ssl_read(&c->ssl,buf+n,limit+EXCESS-n);
        if(!res || res==MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY){closed=res!=0;break;}
        if(AGAIN(res)){if(!wait5(j,c,res,start))goto finish;continue;}
        if(res<0)goto finish;
        n+=res;start=mbedtls_ms_time();
        if(!j->progress(phase,n,0)){why="Installation cancelled.";goto finish;}
    }
    buf[n]=0;
    why="Incomplete or unexpected response from RISC OS Open.";
    ok=http5(buf,n,limit,length,closed);
finish:
    if(c->fd>=0)close(c->fd);
    mbedtls_ssl_free(&c->ssl);mbedtls_ssl_config_free(&c->conf);
    mbedtls_x509_crt_free(&c->roots);mbedtls_ctr_drbg_free(&c->rng);
    free(c);
    if(!ok){
        free(buf);buf=NULL;
        if(!j->error[0])snprintf(j->error,sizeof j->error,"%s",why);
    }
    return buf;
}
