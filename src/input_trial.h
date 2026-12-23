/* SPDX-License-Identifier: GPL-2.0-or-later
 * Reproducible guest-only stimulus. This never types into the host or
 * accesses the host input device. Call before the indicated guest slot. */
#define INPUT_END 620000000ULL
#define DISC_END 760000000ULL
#define HOST_END 920000000ULL
static void host_input(uint64_t slots) {
    /* Use guest F12, catalogue the share, then read its welcome file. */
    static const char keys[]="abcdefghijklmnopqrstuvwxyz :$.\n";
    static const unsigned char code[]={65,99,82,50,34,67,83,84,37,69,70,86,101,
        85,54,55,16,51,81,35,53,100,33,66,68,97,98,72,18,103,73};
    unsigned char state[128]={0};
    if(slots<540000000 || slots%2000000)return;
    if(slots%4000000){release_input();return;}
    if(slots==540000000){state[29]=1;apply_keys(state);return;}
    if(slots<560000000)return;
    const char *cmd=slots<712000000?"cat hostfs::hostfs.$\n":"type hostfs::hostfs.$.welcome\n";
    unsigned i=(unsigned)((slots-(slots<712000000?560000000:712000000))/4000000);
    if(i>=strlen(cmd))return;
    if(cmd[i]==':' || cmd[i]=='$')state[3]=1;
    state[code[strchr(keys,cmd[i])-keys]]=1;
    apply_keys(state);
}
static void trial_input(uint64_t slots,int disk) {
    unsigned char state[128]={0};
    /* F12, then "echo Pi4" and Return at the guest prompt. */
    static const unsigned char command[]={34,82,84,54,98,55,37,18,73};
    if(slots==520000000)pointer_sample(1,100,100,0);
    if(slots==522000000)pointer_sample(1,160,132,0);
    if(slots==524000000)pointer_sample(0,0,0,0);
    if(slots==540000000){state[29]=1;apply_keys(state);}
    if(slots==542000000)release_input();
    if(disk && slots>=640000000){
        /* Catalogue ADFS drive 4. Only fixed, read-only guest commands. */
        static const unsigned char cat[]={82,65,35,98,65,50,67,81,72,72,18,103,18,73};
        if(slots>=696000000 || slots%2000000)return;
        unsigned index=(unsigned)((slots-640000000)/4000000);
        if(slots%4000000==0) {
            if(index==8 || index==9 || index==12)state[3]=1;
            state[cat[index]]=1;
            apply_keys(state);
        } else release_input();
    } else if(slots>=560000000 && slots<596000000 && slots%2000000==0){
        unsigned index=(unsigned)((slots-560000000)/4000000);
        if(slots%4000000==0) {
            if(index==5)state[3]=1;
            state[command[index]]=1;
            apply_keys(state);
        } else release_input();
    }
}