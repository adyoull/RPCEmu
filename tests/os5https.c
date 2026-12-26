/* SPDX-License-Identifier: GPL-2.0-or-later
 * The installer's downloader against a stand-in for the AcornSSL module.
 * The stand-in keeps the module's rules (background handshake, "not
 * connected" until it ends, Internet error numbers, a socket the caller
 * still has to close) but passes plain bytes to a server on this machine. */
#include "os5.h"
#include "os5https_host.h"
#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/wait.h>
#define HANDLE 0x7a551000
int test_port;
static struct {
    int absent,noload,refuse_session,refuse_name,refuse_prompt,bad,drop,stall,block,most,early_close;
} fault;
static struct {int fd,open,nonblock,prompt,named,handshake,loads,sessions,closes;} ssl;
static unsigned jump;
static int stop_after;
static _kernel_oserror problem;
static _kernel_oserror *fail(int number,const char *text){
    problem.errnum=number;strcpy(problem.errmess,text);return &problem;
}
int __get_ro_socket(int fd){return fd;}
int _swi(int swi,unsigned mask,...){
    static unsigned clock;
    (void)mask;assert(swi==OS_ReadMonotonicTime);
    return (int)(clock+=1+jump);
}
_kernel_oserror *_swix(int swi,unsigned mask,...){
    va_list a;
    _kernel_oserror *e=NULL;
    (void)mask;va_start(a,mask);
    if(swi==OS_CLI){
        assert(!strcmp(va_arg(a,char *),"RMLoad System:Modules.Network.URL.AcornSSL"));
        ssl.loads++;
        if(fault.noload)e=fail(0xd6,"File not found");else fault.absent=0;
    }else if(fault.absent)e=fail(0x1e6,"SWI not known");
    else if(swi==0x50f8d)*va_arg(a,int *)=109;
    else if(swi==0x50f88){
        ssl.fd=va_arg(a,int);
        assert(!va_arg(a,int) && !va_arg(a,int));
        if(fault.refuse_session)e=fail(0x813f22,"Security libraries unable to initialise");
        else {*va_arg(a,int *)=HANDLE;ssl.open=1;ssl.sessions++;ssl.handshake=4;}
    }else{
        assert(va_arg(a,int)==HANDLE && ssl.open);
        if(swi==0x50f84){ssl.open=0;ssl.closes++;}
        else if(swi==0x50f8b){
            assert(va_arg(a,int)==0xffff);
            int option=va_arg(a,int);
            const void *value=va_arg(a,void *);
            assert(va_arg(a,int)==4);
            if(option==0x11e0){
                if(fault.refuse_name)e=fail(0x20e2a,"Protocol not available");
                else {assert(!strcmp(value,SERVER));ssl.named=1;}
            }else{
                assert(option==0x11e1);
                if(fault.refuse_prompt)e=fail(0x20e2a,"Protocol not available");
                else ssl.prompt=*(const int *)value;
            }
        }else if(swi==0x50f81){
            assert(va_arg(a,int)==(int)0x8004667e);ssl.nonblock=*va_arg(a,int *);
        }else{
            assert(swi==0x50f87 || swi==0x50f8f);
            char *buf=va_arg(a,void *);
            int len=va_arg(a,int),flags=va_arg(a,int),*done=va_arg(a,int *);
            assert(ssl.nonblock && ssl.named && !ssl.prompt && len>0);
            if(swi==0x50f8f)assert(!fault.bad && !fault.early_close && !ssl.handshake);
            if(ssl.handshake){
                if(fault.stall){}
                else if(!--ssl.handshake && fault.bad)e=fail(0x813f27,"Handshake error (state 9,984)");
                if(!e)e=fail(0x20e39,"Socket is not connected");
            }else if(fault.early_close)*done=0;
            else if(fault.block && ++fault.block%3)e=fail(0x20e23,"Operation would block");
            else{
                if(fault.most && len>fault.most)len=fault.most;
                int n=swi==0x50f87?recv(ssl.fd,buf,len,flags==2?MSG_PEEK:0):send(ssl.fd,buf,len,MSG_NOSIGNAL);
                if(n>=0)*done=n;
                else if(errno==EAGAIN)e=fail(0x20e23,"Operation would block");
                else e=fail(0x20e36,"Connection reset by peer");
            }
        }
    }
    va_end(a);return e;
}
static int progress(const char *phase,unsigned n,unsigned limit){
    (void)phase;(void)n;(void)limit;
    return !stop_after || --stop_after;
}
/* Serve one reply. Hang up afterwards, by reset if asked. */
static pid_t serve(int listener,const char *reply,size_t size,int reset){
    pid_t pid=fork();
    assert(pid>=0);
    if(pid)return pid;
    signal(SIGPIPE,SIG_IGN);
    int fd=accept(listener,NULL,NULL);
    char request[1024];
    size_t n=0;
    while(n<sizeof request-1){
        ssize_t got=recv(fd,request+n,sizeof request-1-n,0);
        if(got<=0)_exit(0);
        n+=got;request[n]=0;
        if(strstr(request,"\r\n\r\n"))break;
    }
    int ok=strstr(request,"GET /page HTTP/1.1\r\nHost: localhost\r\n")==request && strstr(request,"Connection: close\r\n");
    for(size_t sent=0;sent<size;){
        ssize_t did=send(fd,reply+sent,size-sent,0);
        if(did<=0)break;
        sent+=did;
    }
    if(reset){
        struct linger now={1,0};
        usleep(50000);
        setsockopt(fd,SOL_SOCKET,SO_LINGER,&now,sizeof now);
    }
    close(fd);_exit(ok?0:1);
}
static int listen_here(void){
    struct sockaddr_in addr;
    socklen_t size=sizeof addr;
    memset(&addr,0,sizeof addr);
    addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    int listener=socket(AF_INET,SOCK_STREAM,0);
    assert(listener>=0 && !bind(listener,(struct sockaddr *)&addr,sizeof addr) && !listen(listener,1));
    assert(!getsockname(listener,(struct sockaddr *)&addr,&size));
    test_port=ntohs(addr.sin_port);
    return listener;
}
static void run(const char *name,const char *reply,size_t size,const char *want,size_t length,const char *error){
    Install5 j;
    memset(&j,0,sizeof j);memset(&ssl,0,sizeof ssl);
    ssl.fd=-1;ssl.prompt=-1;j.progress=progress;
    int listener=listen_here(),lowest=dup(0);
    close(lowest);
    pid_t pid=serve(listener,reply,size,fault.drop);
    size_t got=123;
    Byte5 *page=os5_get(&j,"/page",4u<<20,&got);
    printf("%-24s %s\n",name,page?"received":j.error);
    fflush(stdout);
    if(want)assert(page && got==length && !memcmp(page,want,length) && !page[length] && !j.error[0] && !ssl.prompt);
    else assert(!page && !got && strstr(j.error,error));
    free(page);
    assert(!ssl.open && ssl.closes==ssl.sessions);
    int again=dup(0);
    assert(again==lowest);close(again);          /* no socket left open */
    int status=0;
    close(listener);
    if(!want)kill(pid,SIGTERM);
    assert(waitpid(pid,&status,0)==pid);
    if(want)assert(WIFEXITED(status) && !WEXITSTATUS(status));
    memset(&fault,0,sizeof fault);jump=0;stop_after=0;
}
#define TEXT(name,reply,want,error) run(name,reply,strlen(reply),want,want?strlen(want):0,error)
#define OK "HTTP/1.1 200 OK\r\n"
#define PAGE OK "Content-Length: 5\r\n\r\nhello"
int main(void){
    const char *none=NULL;
    TEXT("length",PAGE,"hello","");
    TEXT("chunks",OK "Transfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n","hello world","");
    fault.most=1;fault.block=1;TEXT("a byte at a time",PAGE,"hello","");
    fault.absent=1;TEXT("module loaded",PAGE,"hello","");
    fault.refuse_prompt=1;TEXT("no prompt option",PAGE,none,"Cannot disable certificate prompts");
    fault.absent=fault.noload=1;TEXT("no module",PAGE,none,"AcornSSL module");
    fault.refuse_session=1;TEXT("no session",PAGE,none,"AcornSSL: Security");
    fault.refuse_name=1;TEXT("no name check",PAGE,none,"AcornSSL: Protocol");
    fault.bad=1;TEXT("certificate refused",PAGE,none,"Handshake error");
    fault.early_close=1;TEXT("closed before request",PAGE,none,"closed during verification");
    fault.stall=1;jump=50;TEXT("handshake stalls",PAGE,none,"Timed out");
    fault.stall=1;stop_after=9;TEXT("cancelled",PAGE,none,"cancelled");
    fault.drop=1;TEXT("reset",OK "Content-Length: 9\r\n\r\nhello",none,"HTTPS: Connection reset");
    TEXT("cut short",OK "Content-Length: 9\r\n\r\nhello",none,"Incomplete");
    TEXT("cut in a chunk",OK "Transfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n",none,"Incomplete");
    TEXT("no length",OK "\r\nhello",none,"Incomplete");
    TEXT("not found","HTTP/1.1 404 Not Found\r\nContent-Length: 5\r\n\r\nhello",none,"unexpected");
    /* Larger than any buffer on the way, with every byte checked. */
    size_t length=3000000,head;
    char *reply=malloc(length+100);
    assert(reply);
    head=sprintf(reply,OK "Content-Length: %u\r\n\r\n",(unsigned)length);
    for(size_t i=0;i<length;i++)reply[head+i]=(char)(i*7+(i>>8));
    run("3 MB",reply,head+length,reply+head,length,"");
    char *large=calloc(1,5u<<20);
    assert(large);
    sprintf(large,OK "Content-Length: 5242000\r\n\r\n");
    run("over the limit",large,5u<<20,NULL,0,"too large");
    free(large);free(reply);
    puts("HTTPS downloader passed");
    return 0;
}
