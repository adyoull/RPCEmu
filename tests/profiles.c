/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "profile.h"
#include "share.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/file.h>
int main(void) {
    char names[MACHINE_LIMIT][NAME_SIZE];
    unsigned char bytes[256]={0};
    Catalogue cat;
    assert(!profile_type("Machines") && !profile_type("CMOS"));
    assert(profile_list(names)==1 && !strcmp(names[0],"Default"));
    assert(!strcmp(profile.share,"HostFS") && !strcmp(profile.cmos,"CMOS"));
    assert(profile_store(bytes) && !profile_type("CMOS"));
    assert(!profile_create("default") && !profile_create("A.B") && !profile_create("../X"));
    assert(!profile_create("<Root>") && !profile_create("LongerThanTen") && !profile_create(""));
    assert(!share_start());
    assert(profile_shared() && profile_shared());
    assert(profile_write(SHARED_ROOT SEP "Common","abc",3));
    assert(profile_create("Six") && !profile_create("sIX"));
    assert(!strcmp(profile.share,"Machines/Six/HostFS") && !strcmp(profile.order,"Machines/Six/Modules/Order"));
    assert(profile_lock() && !profile_select("Default") && !profile_create("X"));
    int other=open(profile.lock,O_RDWR);
    assert(other>=0 && flock(other,LOCK_EX|LOCK_NB)<0);
    close(other);
    assert(profile_load(bytes)==0);
    bytes[128]=42;
    assert(profile_store(bytes));
    bytes[128]=43;
    assert(profile_store(bytes));
    assert(profile_write("Machines/Six/HostFS/Owned","abc",3));
    assert(share_start() && !share_info(PRIVATE_DISC,"Owned",&cat) && cat.type==1);
    assert(!share_info(PRIVATE_DISC,"CMOS",&cat) && !cat.type);
    assert(shared_online && shared_icon && !share_info(SHARED_DISC,"Common",&cat) && cat.size==3);
    assert(!share_info(SHARED_DISC,"Owned",&cat) && !cat.type);
    assert(!share_info(PRIVATE_DISC,"Common",&cat) && !cat.type);
    profile_unlock();
    assert(profile_create("Classic") && profile_lock());
    assert(share_start() && !share_info(PRIVATE_DISC,"Owned",&cat) && !cat.type);
    assert(shared_online && shared_icon && !share_info(SHARED_DISC,"Common",&cat) && cat.size==3);
    assert(!strcmp(profile.shared_ro,"Machines/Classic/SharedRO"));
    assert(profile_shared_writable());
    assert(profile_write("Machines/Classic/AllowShare","legacy",6));
    assert(profile_shared_writable());
    assert(profile_write(profile.shared_ro,"",0) && !profile_shared_writable());
    assert(profile_load(bytes)==0);
    bytes[128]=71;
    assert(profile_store(bytes));
    profile_unlock();
    assert(profile_list(names)==3 && !strcmp(names[1],"Classic") && !strcmp(names[2],"Six"));
    assert(profile_select("Six") && profile_lock());
    assert(profile_shared_writable());
    assert(share_start() && shared_online && shared_icon);
    assert(profile_load(bytes)==1 && bytes[128]==43);
    assert(profile_write(profile.cmos,"bad",3) && profile_load(bytes)==-1);
    profile_unlock();
    assert(profile_select("Classic") && profile_lock());
    assert(!profile_shared_writable());
    assert(share_start() && !shared_icon && shared_online);
    assert(!share_info(SHARED_DISC,"Common",&cat) && cat.size==3);
    assert(profile_load(bytes)==1 && bytes[128]==71);
    profile_unlock();
    assert(profile_select("Default") && !profile_type("CMOS"));
    assert(profile_shared_writable());
    puts("PASS Shared Drive defaults, legacy AllowShare, persistent per-machine opt-out");
    assert(!symlink("Classic","Machines/Bad") && !profile_select("Bad"));
    puts("PASS machine selection, CMOS reload and bounds, lock, private HostFS roots");
    return 0;
}
