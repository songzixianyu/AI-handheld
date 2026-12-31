/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "services/store/store_pack.h"
#include "services/store/store_config.h"
#include "library.h"
#include "services/storage/md_library.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <rtthread.h>
#include "services/network/hub_http.h"
#include <sys/statfs.h>
#include <dfs_fs.h>
#define DIR FAT_DIR
#include <ff.h>
#undef DIR
#include <stdlib.h>
#include <limits.h>

#define TMP_DIR STORE_ROOT "/.CZLTMP"
#define BAK_DIR STORE_ROOT "/.CZLOLD"

static bool read_exact(FILE *f,void *dst,unsigned n)
{
    return fread(dst,1,n,f)==n;
}

/* Round each payload to the card's allocation unit. Once downloaded,
 * STORE_TEMP and the previous install already occupy their own blocks. */
static unsigned card_unit(struct statfs *fs)
{
    /* dfs_elm_statfs reports sectors, FAT allocates complete clusters. */
    const struct dfs_filesystem *mount=dfs_filesystem_lookup("/sdcard");
    if(!mount || !mount->data || !mount->ops || strcmp(mount->ops->name,"elm") ||
       statfs("/sdcard",fs) || !fs->f_bsize)return 0;
    const FATFS *fat=mount->data;
    return fat->csize*fs->f_bsize;
}

static uint64_t rounded(uint64_t size,unsigned unit)
{
    return (size+unit-1)/unit*unit;
}

static bool enough(const struct statfs *fs,uint64_t need)
{
    uint64_t free_bytes=(uint64_t)fs->f_bfree*fs->f_bsize;
    if(need<=free_bytes)return true;
    uint64_t kb=(need-free_bytes+1023)/1024;
    store_missing=kb<=UINT_MAX?(unsigned)kb:0;
    return false;
}

enum store_dl store_space(unsigned size)
{
    struct statfs fs;
    store_missing=0;
    if(size>MD_FILE_MAX)return DL_RANGE;
    unsigned unit=card_unit(&fs);
    if(!unit)return DL_STORAGE;
    return enough(&fs,rounded(size,unit))?DL_OK:DL_FULL;
}

/* DFS reports missing files as -ENOENT, host tests use POSIX errno. */
static int dir_exists(const char *path)
{
    struct stat st;
    if(!stat(path,&st))return S_ISDIR(st.st_mode)?1:-1;
    int err=rt_get_errno();
    return err==ENOENT || err==-ENOENT?0:-1;
}

static bool drop_dir(const char *path)
{
    return lib_clean_dir(path,!strcmp(path,TMP_DIR)?LIB_DISCARD_TEMP:LIB_REMOVE)==LIB_DIR_OK;
}

/* Drop only the unpack scratch dir. STORE.TMP is the downloaded package. */
enum store_dl store_reclaim(void)
{
    int tmp=dir_exists(TMP_DIR);
    if(tmp<0)return DL_STORAGE;
    if(tmp && !drop_dir(TMP_DIR))return DL_STORAGE;
    return DL_OK;
}

static enum store_dl copy_payload(FILE *in,const char *name,unsigned size,bool (*stop)(void))
{
    char path[128];
    if(snprintf(path,sizeof path,TMP_DIR "/%s",name)>=(int)sizeof path)return DL_FORMAT;
    FILE *out=fopen(path,"wb");
    if(!out)return DL_STORAGE;
    unsigned char buf[4096];
    unsigned actual=0,expected=0;
    bool bank=strstr(name,".BIN")!=NULL,first=bank;
    enum store_dl rc=DL_OK;
    while(size){
        unsigned ask=size>sizeof buf?sizeof buf:size;
        if(stop()){rc=DL_IDLE;break;}
        if(!read_exact(in,buf,ask) || fwrite(buf,1,ask,out)!=ask){rc=DL_STORAGE;break;}
        if(bank){
            if(first)memcpy(&expected,buf,4);
            actual=md_crc(actual,buf+(first?4:0),ask-(first?4:0));
            first=false;
        }
        size-=ask;
    }
    if(fclose(out))rc=DL_STORAGE;
    if(rc==DL_OK && bank && actual!=expected)rc=DL_HASH;
    return rc;
}

/* CZL2 extends the flat root with ordered pairs S<n>/PIXELS.BIN, SOUND.BIN.
 * Parse only these canonical paths. Never extract arbitrary relative names. */
static enum store_dl walk(FILE *f,char *id,unsigned cap,bool write,bool (*stop)(void))
{
    unsigned char n,k;
    char magic[4],name[32];
    unsigned count=0,seen=0,stage=0;
    bool pending=false;
    struct statfs fs;
    unsigned unit=card_unit(&fs);
    if(!unit)return DL_STORAGE;
    uint64_t need=unit;
    /* FatFs can clamp a seek past EOF. Check each declared payload against
     * the actual length before asking about a replacement or writing files. */
    if(fseek(f,0,SEEK_END))return DL_STORAGE;
    long length=ftell(f);
    if(length<0 || fseek(f,0,SEEK_SET))return DL_STORAGE;
    if(!read_exact(f,magic,4) || (memcmp(magic,"CZL1",4) && memcmp(magic,"CZL2",4)) ||
       !read_exact(f,&n,1) || !n || n>=cap || !read_exact(f,id,n))return DL_FORMAT;
    bool multi=magic[3]=='2';
    id[n]=0;
    if(strlen(id)!=n || !lib_folder(id) || !read_exact(f,&count,multi?4:1) ||
       count<4 || (!multi && count>5))return DL_FORMAT;
    unsigned roots=0;
    for(unsigned i=0;i<count;i++){
        unsigned size;
        if(stop())return DL_IDLE;
        if(!read_exact(f,&k,1) || !k || k>=sizeof name || !read_exact(f,name,k) ||
           !read_exact(f,&size,4))return DL_FORMAT;
        long pos=ftell(f);
        if(pos<0 || pos>length || size>(unsigned long)(length-pos))return DL_FORMAT;
        name[k]=0;
        if(strlen(name)!=k)return DL_FORMAT;
        char *slash=strchr(name,'/');
        const char *leaf=slash?slash+1:name;
        unsigned bit=lib_asset(leaf,size);
        if(!bit)return DL_FORMAT;
        if(!slash){
            if(stage || (seen&bit))return DL_FORMAT;
            seen|=bit;
            roots++;
        }else{
            *slash=0;
            if(!multi || name[0]!='S' || !lib_stage(name))return DL_FORMAT;
            unsigned number=strtoul(name+1,NULL,10);
            if(pending){
                if(number!=stage || strcmp(leaf,"SOUND.BIN"))return DL_FORMAT;
            }else{
                if(number<=stage || strcmp(leaf,"PIXELS.BIN"))return DL_FORMAT;
                stage=number;
                need+=unit;
                if(write){
                    char dir[96];
                    snprintf(dir,sizeof dir,TMP_DIR "/%s",name);
                    if(mkdir(dir,0777))return DL_STORAGE;
                }
            }
            pending=!pending;
            *slash='/';
        }
        need+=rounded(size,unit);
        if(write){
            enum store_dl rc=copy_payload(f,name,size,stop);
            if(rc!=DL_OK)return rc;
        }else if(fseek(f,size,SEEK_CUR))return DL_FORMAT;
    }
    if(roots<4 || roots>5 || pending || !lib_asset_set(seen,stage!=0))return DL_FORMAT;
    if(ftell(f)!=length)return DL_FORMAT;
    /* Reserve long-name directory records for all stage entries. */
    need+=rounded((uint64_t)(count-roots)/2*64+384,unit)-unit;
    return write || enough(&fs,need)?DL_OK:DL_FULL;
}

enum store_dl store_unpack(const char *pack,const char *file_name,bool replace)
{
    return store_extract(pack,file_name,replace,cancelled);
}

enum store_dl store_extract(const char *pack,const char *file_name,bool replace,bool (*stop)(void))
{
    FILE *f;
    char id[64],dest[96],expect[72];
    if(!pack || !file_name || !stop)return DL_STORAGE;
    if(stop())return DL_IDLE;
    enum store_dl rc=store_reclaim();
    if(rc!=DL_OK)return rc;
    f=fopen(pack,"rb");
    if(!f)return DL_STORAGE;
    rc=walk(f,id,sizeof id,false,stop);
    fclose(f);
    if(rc!=DL_OK)return rc;
    snprintf(expect,sizeof expect,"%s.CZL",id);
    if(strcasecmp(file_name,expect))return DL_FORMAT;
    if(snprintf(dest,sizeof dest,STORE_ROOT "/%s",id)>=(int)sizeof dest)return DL_STORAGE;
    int exists=dir_exists(dest);
    if(exists<0)return DL_STORAGE;
    if(exists && !replace)return DL_CONFLICT;
    if(exists){
        int rc=lib_clean_dir(dest,LIB_CHECK_GAME);
        if(rc==LIB_DIR_EXTRA)return DL_EXTRA;
        if(rc!=LIB_DIR_OK)return DL_STORAGE;
    }
    /* An interrupted swap may have left the only copy of a game here. */
    if(exists && dir_exists(BAK_DIR))return DL_BACKUP;
    if(mkdir(TMP_DIR,0777))return DL_STORAGE;
    f=fopen(pack,"rb");
    char check[64];
    rc=f?walk(f,check,sizeof check,true,stop):DL_STORAGE;
    if(f)fclose(f);
    if(rc==DL_OK && strcmp(check,id))rc=DL_FORMAT;
    /* Validate the extracted manifest and its banks before moving the old game. */
    if(rc==DL_OK){
        int status=lib_clean_dir(TMP_DIR,LIB_CHECK_GAME);
        if(status!=LIB_DIR_OK)rc=status==LIB_DIR_EXTRA?DL_FORMAT:DL_STORAGE;
    }
    if(rc==DL_OK && stop())rc=DL_IDLE;
    if(rc!=DL_OK){
        drop_dir(TMP_DIR);
        return rc;
    }
    if(exists && rename(dest,BAK_DIR)){
        drop_dir(TMP_DIR);
        return DL_STORAGE;
    }
    if(rename(TMP_DIR,dest)){
        if(exists && rename(BAK_DIR,dest))rc=DL_BACKUP;
        else rc=DL_STORAGE;
        drop_dir(TMP_DIR);
        return rc;
    }
    if(exists && !drop_dir(BAK_DIR))return DL_BACKUP;
    return DL_OK;
}
