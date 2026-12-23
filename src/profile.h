/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef NRPC_PROFILE_H
#define NRPC_PROFILE_H
#include <stddef.h>
#ifdef __riscos__
#define APP "<NRPX$Dir>."
#define SEP "."
#else
#define APP ""
#define SEP "/"
#endif
#define SHARED_ROOT APP "Shared"
int profile_shared(void);
int profile_shared_writable(void);
#define MACHINES APP "Machines"
#define MACHINE_LIMIT 64
#define NAME_SIZE 11
typedef struct {
    char name[NAME_SIZE],dir[64],choices[80],rom[80],share[80],allow[80],shared_ro[80];
    char modules[80],order[80],cmos[80],lock[80];
} Profile;
extern Profile profile;
int profile_name(const char *name);
int profile_select(const char *name);
int profile_create(const char *name);
int profile_list(char names[][NAME_SIZE]);
int profile_type(const char *path);
int profile_lock(void);
void profile_unlock(void);
int profile_load(unsigned char *bytes);
int profile_store(const unsigned char *bytes);
int profile_write(const char *path,const void *data,size_t bytes);
#endif
