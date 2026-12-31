/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "services/storage/czl_import.h"
#include "services/storage/md_library.h"
#include "services/store/store_config.h"
#include "services/store/store_pack.h"
#include "drivers/power/hub_monitor.h"
#include "library.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

struct czl_status czl;
struct package { struct package *next; char name[]; };
static struct package *head;

static void pop(void)
{
    struct package *old=head;
    head=old->next;
    free(old);
}

static void failure(const char *name,enum store_dl error)
{
    if(!czl.failed){
        czl.error=error;
        snprintf(czl.problem,sizeof czl.problem,"%s",name);
    }
    czl.failed++;
}

/* Snapshot names before touching the FAT directory. Never hold a DIR open
 * during extraction, removal, a confirmation prompt or a USB handoff. */
bool czl_begin(bool boot)
{
    if(head || !library_scanned() || !lib_has_packages() || !library_ready())return false;
    czl=(struct czl_status){.boot=boot};
    struct package **tail=&head;
    DIR *d=opendir(STORE_ROOT);
    bool ok=d!=NULL;
    while(ok){
        errno=0;
        struct dirent *entry=readdir(d);
        if(!entry){ok=!errno;break;}
        if(lib_progress && !lib_progress()){ok=false;break;}
        const char *name=entry->d_name;
        if(!lib_czl_name(name))continue;
        char path[sizeof STORE_ROOT+256],id[64];
        struct stat st;
        int n=snprintf(path,sizeof path,STORE_ROOT "/%s",name);
        if(n<0 || (size_t)n>=sizeof path || stat(path,&st)){ok=false;break;}
        if(!S_ISREG(st.st_mode))continue;
        if(!store_game_dir(name,id,sizeof id)){
            failure(strlen(name)<sizeof czl.problem?name:"*.CZL",DL_FORMAT);
            continue;
        }
        size_t bytes=strlen(name)+1;
        struct package *p=malloc(sizeof *p+bytes);
        if(!p){ok=false;break;}
        memcpy(p->name,name,bytes);
        p->next=NULL;
        *tail=p;
        tail=&p->next;
        czl.total++;
    }
    if(d && closedir(d))ok=false;
    if(!ok){
        while(head)pop();
        czl.total=0;
        failure("/Games/",DL_STORAGE);
    }
    if(head)strcpy(czl.file,head->name);
    else if(czl.failed)czl.phase=CZL_REPORT;
    return head || czl.failed;
}

/* A FAT short alias is not consent to replace a different long name. */
static bool same_directory(void)
{
    char id[64];
    if(!store_game_dir(czl.file,id,sizeof id))return false;
    DIR *d=opendir(STORE_ROOT);
    if(!d)return false;
    bool match=false;
    struct dirent *entry;
    while((entry=readdir(d))){
        if(!strcasecmp(id,entry->d_name)){match=true;break;}
    }
    return !closedir(d) && match;
}

static bool stop_copy(void)
{
    return (lib_progress && !lib_progress()) || hub_shutdown_seconds(false)!=0;
}

static enum store_dl install(bool replace)
{
    char path[sizeof STORE_ROOT+sizeof czl.file];
    struct stat st;
    snprintf(path,sizeof path,STORE_ROOT "/%s",czl.file);
    if(!library_ready() || stat(path,&st) || !S_ISREG(st.st_mode))return DL_STORAGE;
    if((uint64_t)st.st_size>MD_FILE_MAX)return DL_RANGE;
    if(replace && !same_directory())return DL_EXTRA;
    enum store_dl rc=store_extract(path,czl.file,replace,stop_copy);
    if(rc==DL_CONFLICT && !same_directory())return DL_EXTRA;
    if(rc==DL_OK){
        czl.installed++;
        /* Only consume the original after validation and directory commit. */
        if(unlink(path))return DL_RESCAN;
    }
    return rc;
}

bool czl_step(bool confirm,bool skip)
{
    if(czl.phase==CZL_REPORT)return !confirm && !skip;
    bool replace=czl.phase==CZL_ASK;
    if(replace && !confirm && !skip)return true;
    if(!head)return false;
    if(!skip){
        enum store_dl rc=install(replace);
        if(rc==DL_CONFLICT){czl.phase=CZL_ASK;return true;}
        if(rc==DL_IDLE)return true; /* Power warning, retry after recovery. */
        if(rc!=DL_OK)failure(czl.file,rc);
    }
    pop();
    czl.done++;
    if(head){
        strcpy(czl.file,head->name);
        czl.phase=CZL_WORK;
    }else if(czl.failed)czl.phase=CZL_REPORT;
    else return false;
    return true;
}
