/* SPDX-License-Identifier: GPL-2.0-or-later
 * Optional isolated-lab test, deliberately excluded from end-user binaries.
 * Run only in a fresh private emulator with no MWC provider or module.
 * Set NCore$Dir to the disposable test directory. */
#include <stdio.h>
#include <string.h>
#include <kernel.h>
#include <swis.h>
#include <unixlib/local.h>
int __riscosify_control=__RISCOSIFY_NO_PROCESS;
#define BASE 0x5ff40
static const char *names[]={"Enumerate","Claim","Start","Stop","Status","Allocate","Signal","Release"};
static int registered(void) {
    return !_swix(OS_Module,_INR(0,1),18,"CoreManager");
}
static int unclaimed(void) {
    int n;
    if(registered() || !_swix(OS_SWINumberFromString,_IN(1)|_OUT(0),"MWC_Info",&n)
       || !_swix(OS_SWINumberFromString,_IN(1)|_OUT(0),"CoreManager_Enumerate",&n))return 0;
    for(int i=0;i<64;i++){
        char buf[128]={0};
        int len=0;
        if(_swix(OS_SWINumberToString,_INR(0,2)|_OUT(2),BASE+i,buf,sizeof buf,&len) ||
           len<4 || len>=(int)sizeof buf || memcmp(buf,"User",4))return 0;
    }
    return 1;
}
static int check(void) {
    int n;
    if(!registered())return 0;
    for(int i=0;i<8;i++){
        char buf[96];
        snprintf(buf,sizeof buf,"CoreManager_%s",names[i]);
        if(_swix(OS_SWINumberFromString,_IN(1)|_OUT(0),buf,&n) || n!=BASE+i)return 0;
        _kernel_swi_regs r={{0}};
        _kernel_oserror *err=_kernel_swi(n,&r,&r);
        if(i==0 || i==4){
            if(err || r.r[0] || r.r[1] || r.r[2] || r.r[3])return 0;
        } else if(!err || !strstr(err->errmess,"execution disabled"))return 0;
    }
    return 1;
}
int main(int argc,char **argv){
    if(argc!=2 || strcmp(argv[1],"-isolated"))return 2;
    FILE *f=fopen("<NCore$Dir>.Report","a");
    if(!f)return 1;
    int result=1;
    if(!unclaimed())fputs("SKIP collision or uncertain environment\n",f);
    else if(_swix(OS_CLI,_IN(0),"RMLoad <NCore$Dir>.CoreManager"))fputs("FAIL RMLoad\n",f);
    else {
        int ok=check();
        fprintf(f,"Module registered, eight entry checks %s\n",ok?"passed":"failed");
        int removed=!_swix(OS_CLI,_IN(0),"RMKill CoreManager") && unclaimed();
        fprintf(f,"Removal and free SWI chunk %s\n",removed?"confirmed":"unconfirmed");
        result=!(ok && removed);
    }
    fclose(f);
    return result;
}