/* SD library. Only game.json contents and the lengths of required files are
 * consulted here. Payload CRCs and VM setup belong to the selected game. */
#ifdef GA_SD_PACKAGE
#include "library.h"
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <limits.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <stdbool.h>
#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { MANIFEST_MAX=4096, JSON_DEPTH=8 };
/* Grow metadata in small pages. Sorting moves pointers, never the strings. */
enum { PAGE_GAMES=16 };
struct page { struct page *next; LibGame item[PAGE_GAMES]; };
struct index_set {
    struct page *pages;
    LibGame **items;
    unsigned *order;
    LibIssue *issues;
    unsigned invalid;
    bool has_packages;
    int count,capacity;
};
static struct index_set current;
int (*lib_progress)(void);


static void release_index(struct index_set *s)
{
    while(s->pages){
        struct page *page=s->pages;
        s->pages=page->next;
        free(page);
    }
    free(s->items);
    free(s->order);
    free(s->issues);
}

static int append(struct index_set *s,const LibGame *item)
{
    if(s->count==s->capacity){
        if(s->capacity>INT_MAX/2/(int)sizeof *s->items)return 0;
        int cap=s->capacity?s->capacity*2:PAGE_GAMES;
        void *p=realloc(s->items,cap*sizeof *s->items);
        if(!p)return 0;
        s->items=p;
        s->capacity=cap;
    }
    int i=s->count%PAGE_GAMES;
    if(!i){
        struct page *page=malloc(sizeof *page);
        if(!page)return 0;
        page->next=s->pages;
        s->pages=page;
    }
    s->pages->item[i]=*item;
    s->items[s->count++]=&s->pages->item[i];
    return 1;
}

/* Bounded UTF-8 JSON reader, no allocator or host-library dependencies.
 * Unknown fields, including nested objects and arrays, are validated and skipped.
 * Only the four display/dispatch fields are retained. */
typedef const unsigned char *Cursor;
static void spaces(Cursor *p)
{
    while(**p==' ' || **p=='\n' || **p=='\t' || **p=='\r')++*p;
}

static int hex4(Cursor *p)
{
    int value=0;
    for(int i=0;i<4;i++){
        int c=**p;
        if(c>='0' && c<='9')c-='0';
        else if(c>='a' && c<='f')c=c-'a'+10;
        else if(c>='A' && c<='F')c=c-'A'+10;
        else return -1;
        value=value*16+c;
        ++*p;
    }
    return value;
}

/* Caller supplies a NUL-terminated buffer. Never consume the terminator. */
static int codepoint(Cursor *p)
{
    int c=**p;
    if(c<32)return -1;
    ++*p;
    if(c=='\\'){
        c=**p;
        if(!c)return -1;
        ++*p;
        if(c=='"' || c=='\\' || c=='/')return c;
        if(strchr("bfnrt",c))return ' ';
        if(c!='u')return -1;
        c=hex4(p);
        if(c<=0)return -1;
        if(c>=0xd800 && c<=0xdbff){
            if((*p)[0]!='\\' || (*p)[1]!='u')return -1;
            *p+=2;
            int low=hex4(p);
            if(low<0xdc00 || low>0xdfff)return -1;
            return 0x10000+((c-0xd800)<<10)+low-0xdc00;
        }
        if(c>=0xdc00 && c<=0xdfff)return -1;
        return c<32?' ':c;
    }
    if(c<128)return c;
    if(c<0xc2 || c>0xf4)return -1;
    int n=c<0xe0?1:c<0xf0?2:3;
    c&=0x7f>>(n+1);
    for(int j=0;j<n;j++){
        if((**p&0xc0)!=0x80)return -1;
        c=(c<<6)|(**p&63);
        ++*p;
    }
    if((n==2 && c<0x800) || (n==3 && c<0x10000) ||
       (c>=0xd800 && c<=0xdfff) || c>0x10ffff)return -1;
    return c;
}

/* -1 is invalid JSON; 0 means the destination would truncate; 1 is OK. */
static int string_value(Cursor *p,char *out,unsigned cap)
{
    if(**p!='"')return -1;
    ++*p;
    unsigned used=0;
    while(**p!='"'){
        int c=codepoint(p);
        if(c<0)return -1;
        unsigned n=c<128?1:c<0x800?2:c<0x10000?3:4;
        if(out && used+n<cap){
            for(unsigned i=n-1;i;i--){
                out[used+i]=(char)(0x80|(c&63));
                c>>=6;
            }
            out[used]=(char)(c|(n==1?0:n==2?0xc0:n==3?0xe0:0xf0));
        }
        used+=n;
    }
    ++*p;
    if(!out)return 1;
    if(used>=cap){out[0]=0;return 0;}
    out[used]=0;
    return 1;
}
static int digits(Cursor *p)
{
    Cursor start=*p;
    while(**p>='0' && **p<='9')++*p;
    return start!=*p;
}
static int skip_value(Cursor *p,unsigned depth)
{
    int c=**p;
    if(c=='"')return string_value(p,NULL,0)==1;
    if(c=='{' || c=='['){
        if(depth>=JSON_DEPTH)return 0;
        int close=c=='{'?'}':']';
        ++*p;spaces(p);
        if(**p!=close)for(;;){
            if(c=='{'){
                if(string_value(p,NULL,0)<0)return 0;
                spaces(p);
                if(**p!=':')return 0;
                ++*p;spaces(p);
            }
            if(!skip_value(p,depth+1))return 0;
            spaces(p);
            if(**p==close)break;
            if(**p!=',')return 0;
            ++*p;spaces(p);
        }
        ++*p;
        return 1;
    }
    if(c=='t' || c=='f' || c=='n'){
        const char *word=c=='t'?"true":c=='f'?"false":"null";
        size_t len=strlen(word);
        if(strncmp((const char *)*p,word,len))return 0;
        *p+=len;
        return 1;
    }
    if(c=='-')++*p;
    if(**p=='0')++*p;
    else if(!digits(p))return 0;
    if(**p=='.'){++*p;if(!digits(p))return 0;}
    if(**p=='e' || **p=='E'){
        ++*p;
        if(**p=='-' || **p=='+')++*p;
        if(!digits(p))return 0;
    }
    return 1;
}
static int parse_manifest(Cursor p,LibGame *item)
{
    char engine[16],version[24],description[160];
    struct field { const char *key; char *value; unsigned cap; };
    const struct field fields[]={
        {"engine",engine,sizeof engine}, {"name",item->name,sizeof item->name},
        {"version",version,sizeof version},
        {"description",description,sizeof description}
    };
    enum { NFIELDS=sizeof(fields)/sizeof(fields[0]) };
    unsigned seen=0;
    if(!strncmp((const char *)p,"\xef\xbb\xbf",3))p+=3;
    spaces(&p);
    if(*p!='{')return 0;
    p++;
    for(;;){
        char key[16];
        spaces(&p);
        if(string_value(&p,key,sizeof key)<0)return 0;
        spaces(&p);
        if(*p!=':')return 0;
        p++;spaces(&p);
        unsigned i=0;
        while(i<NFIELDS && strcmp(key,fields[i].key))i++;
        if(i<NFIELDS){
            if((seen&(1u<<i)) || string_value(&p,fields[i].value,fields[i].cap)!=1)return 0;
            seen|=1u<<i;
        }else if(!skip_value(&p,1))return 0;
        spaces(&p);
        if(*p=='}')break;
        if(*p!=',')return 0;
        p++;
    }
    p++;spaces(&p);
    if(*p || (seen&3)!=3 || item->name[strspn(item->name," ")]==0)return 0;
    if(!strcmp(engine,"gale-v1"))item->game=G2_GALE;
    else if(!strcmp(engine,"lua2d-v1"))item->game=G2_CART;
    else return -1;
    return 1;
}

static int folder_name(const char *s)
{
    if(!s[0] || s[0]=='.' || s[0]==' ')return 0;
    unsigned i=0;
    for(;s[i];i++){
        unsigned ch=(unsigned char)s[i];
        if(i>=sizeof ((LibGame *)0)->dir-1 || ch<32 || ch>126 ||
           strchr("\\/:*?\"<>|",ch))return 0;
    }
    return s[i-1]!=' ' && s[i-1]!='.';
}
int lib_count(void){return current.count;}
unsigned *lib_filter_order(void){return current.order;}
const LibGame *lib_get(int index)
{
    return index>=0 && index<current.count?current.items[index]:NULL;
}
int lib_path(int index,char *dest,unsigned cap)
{
    const LibGame *item=lib_get(index);
    if(!dest || !cap)return 0;
    dest[0]=0;
    if(!item || strlen(item->path)>=cap)return 0;
    strcpy(dest,item->path);
    return 1;
}

/* The same flat file list is used for CZL import, replacement and removal. */
enum { MANIFEST, SCRIPT, PIXELS, SOUND, GRAPHICS, AUDIO, COVER };
static const struct asset {
    const char *name;
    unsigned lo,hi;
} assets[]={
    [MANIFEST]={"game.json",1,MANIFEST_MAX}, [SCRIPT]={"MAIN.LUA",1,INT_MAX},
    [PIXELS]={"PIXELS.BIN",26,INT_MAX}, [SOUND]={"SOUND.BIN",528,INT_MAX},
    [GRAPHICS]={"GFX.BIN",3546276,3546276}, [AUDIO]={"AUDIO.BIN",135364,135364},
    [COVER]={"cover.bin",320*240*2,320*240*2}
};
enum { ASSET_COUNT=sizeof assets/sizeof assets[0] };

int lib_asset_set(unsigned mask,int staged)
{
    unsigned root=(1u<<MANIFEST)|(1u<<SCRIPT);
    mask&=~(1u<<COVER);
    return mask==(root|(1u<<PIXELS)|(1u<<SOUND)) ||
           (!staged && mask==(root|(1u<<GRAPHICS)|(1u<<AUDIO)));
}

unsigned lib_asset(const char *name,unsigned size)
{
    for(unsigned i=0;i<ASSET_COUNT;i++)
        if(!strcmp(name,assets[i].name) && size>=assets[i].lo && size<=assets[i].hi)
            return 1u<<i;
    return 0;
}

/* Only the SDK's S<number> folders belong to a staged cartridge.
 * Validate all children first. Never recurse into arbitrary user folders. */
int lib_stage(const char *name)
{
    if((*name!='S' && *name!='s') || name[1]<'1' || name[1]>'9')return 0;
    unsigned n=0;
    for(name++;*name;name++){
        if(*name<'0' || *name>'9' || n>(2147483647u-(*name-'0'))/10)return 0;
        n=n*10+(*name-'0');
    }
    return 1;
}

enum dir_mode { CHECK_FLAT, CHECK_GAME, DROP_STAGES, CHECK_STAGE, DROP_STAGE };

/* At most two open directories. Validate every stage before removing any. */
static int walk_game(const char *path,enum dir_mode mode,unsigned *found,int partial)
{
    const unsigned pair=(1u<<PIXELS)|(1u<<SOUND);
    bool child=mode==CHECK_STAGE || mode==DROP_STAGE;
    DIR *d=opendir(path);
    if(!d)return LIB_DIR_ERROR;
    int rc=LIB_DIR_OK;
    char file[192];
    unsigned files=0;
    for(;;){
        errno=0;
        struct dirent *e=readdir(d);
        if(!e){if(errno)rc=LIB_DIR_ERROR;break;}
        if(!strcmp(e->d_name,".") || !strcmp(e->d_name,".."))continue;
        struct stat st;
        if(snprintf(file,sizeof file,"%s/%s",path,e->d_name)>=(int)sizeof file || stat(file,&st)){
            rc=LIB_DIR_ERROR;
            break;
        }
        if(!partial && !(st.st_mode&S_IWUSR)){
            rc=LIB_DIR_ERROR;
            break;
        }
        if(!child && mode!=CHECK_FLAT && S_ISDIR(st.st_mode) && lib_stage(e->d_name)){
            rc=walk_game(file,mode==DROP_STAGES?DROP_STAGE:CHECK_STAGE,NULL,partial);
            if(rc!=LIB_DIR_OK)break;
            files|=1u<<ASSET_COUNT;
            continue;
        }
        unsigned i=0;
        while(i<ASSET_COUNT && strcasecmp(e->d_name,assets[i].name))i++;
        if(i==ASSET_COUNT || !S_ISREG(st.st_mode) || (files&(1u<<i)) ||
           (child && !(pair&(1u<<i))) ||
           (!partial && ((uint64_t)st.st_size<assets[i].lo || (uint64_t)st.st_size>assets[i].hi))){
            rc=LIB_DIR_EXTRA;
            break;
        }
        files|=1u<<i;
    }
    if(closedir(d))return LIB_DIR_ERROR;
    if(rc!=LIB_DIR_OK)return rc;
    if(child && !partial && files!=pair)return LIB_DIR_EXTRA;
    if(found)*found=files;
    if(mode!=DROP_STAGE && mode!=DROP_STAGES)return LIB_DIR_OK;
    for(unsigned i=ASSET_COUNT;i--;){
        if(!(files&(1u<<i)))continue;
        snprintf(file,sizeof file,"%s/%s",path,assets[i].name);
        if(unlink(file))return LIB_DIR_ERROR;
    }
    return rmdir(path)?LIB_DIR_ERROR:LIB_DIR_OK;
}

static const char *inspect_path(const char *base,LibGame *item,int *ok);
int lib_clean_dir(const char *path,int mode)
{
    unsigned files=0;
    int partial=mode==LIB_DISCARD_TEMP;
    struct stat st;
    if(stat(path,&st) || !S_ISDIR(st.st_mode) || !(st.st_mode&S_IWUSR))return LIB_DIR_ERROR;
    int rc=walk_game(path,mode==LIB_CHECK_FLAT?CHECK_FLAT:CHECK_GAME,&files,partial);
    if(rc!=LIB_DIR_OK)return rc;
    if(!partial){
        const unsigned stages=1u<<ASSET_COUNT;
        LibGame item={0};
        if(!lib_asset_set(files&~stages,!!(files&stages)) || inspect_path(path,&item,NULL))
            return LIB_DIR_EXTRA;
    }
    if(mode==LIB_CHECK_FLAT || mode==LIB_CHECK_GAME)return LIB_DIR_OK;
    return walk_game(path,DROP_STAGES,NULL,partial);
}

/* Missing assets invalidate one game. I/O and allocation failures abort the scan. */
static void scan_error(int *ok,int error)
{
    /* RT-Thread DFS maps FatFs lock timeout and LFN allocation failure to -1. */
    if(ok && (error==-1 || error==EIO || error==-EIO || error==ENOMEM || error==-ENOMEM))*ok=0;
}
static int scan_stat(const char *path,struct stat *st,int *ok)
{
    int rc=stat(path,st);
    if(rc)scan_error(ok,errno);
    return rc;
}

/* FAT32 is case-insensitive. The package builder emits these spellings. */
static int has_file(const char *base,unsigned index,int *ok)
{
    struct stat st;
    char path[256];
    const struct asset *a=&assets[index];
    int n=snprintf(path,sizeof path,"%s/%s",base,a->name);
    return n>0 && (unsigned)n<sizeof path && !scan_stat(path,&st,ok) &&
           S_ISREG(st.st_mode) && (uint64_t)st.st_size>=a->lo && (uint64_t)st.st_size<=a->hi;
}
static const char *inspect_banks(const char *base,int *ok)
{
    if(!has_file(base,PIXELS,ok))return "PIXELS.BIN 缺失或无效";
    if(!has_file(base,SOUND,ok))return "SOUND.BIN 缺失或无效";
    return NULL;
}

/* Check only existing S<number> directories. CRCs are checked on load. */
static const char *inspect_stages(const char *base,LibGame *item,int *ok)
{
    DIR *d=opendir(base);
    if(!d){scan_error(ok,errno);return "无法读取游戏目录";}
    const char *reason=NULL;
    for(;;){
        errno=0;
        struct dirent *e=readdir(d);
        if(!e){
            scan_error(ok,errno);
            if(errno)reason="无法读取游戏目录";
            break;
        }
        if(ok && lib_progress && !lib_progress()){*ok=0;break;}
        if(!lib_stage(e->d_name))continue;
        char path[256];
        struct stat st;
        snprintf(path,sizeof path,"%s/%.11s",base,e->d_name);
        if(scan_stat(path,&st,ok))reason="无法读取关卡目录";
        else if(S_ISDIR(st.st_mode))reason=inspect_banks(path,ok);
        if(reason){
            snprintf(item->path,sizeof item->path,"%s/%.11s",item->dir,e->d_name);
            break;
        }
    }
    if(closedir(d)){scan_error(ok,errno);return "无法读取游戏目录";}
    return reason;
}

static const char *inspect_path(const char *base,LibGame *item,int *ok)
{
    char path[256];
    unsigned char data[MANIFEST_MAX+1];
    int fd,got=0;
    unsigned used=0;
    snprintf(path,sizeof path,"%s/game.json",base);
    fd=open(path,O_RDONLY|O_BINARY);
    while(fd>=0 && (got=read(fd,data+used,sizeof data-used))>0){
        used+=(unsigned)got;
        if(used==sizeof data)break;
    }
    int err=fd<0 || got<0?errno:0;
    if(fd>=0 && close(fd) && !err)err=errno;
    scan_error(ok,err);
    if(fd<0)return err==ENOENT || err==-ENOENT?"缺少 game.json":"无法读取 game.json";
    if(got<0 || err)return "读取 game.json 失败";
    if(used>MANIFEST_MAX)return "game.json 超过 4 KB";
    data[used]=0;
    int manifest=used && !memchr(data,0,used)?parse_manifest(data,item):0;
    if(!manifest)return "game.json 格式错误";
    if(manifest<0)return "不支持的游戏引擎";
    if(!has_file(base,SCRIPT,ok))return "MAIN.LUA 缺失或无效";
    if(item->game==G2_GALE){
        struct stat st;
        snprintf(path,sizeof path,"%s/MAIN.LUA",base);
        if(scan_stat(path,&st,ok) || st.st_size>65536)return "MAIN.LUA 读取失败或过大";
        if(!has_file(base,GRAPHICS,ok))return "GFX.BIN 缺失或无效";
        if(!has_file(base,AUDIO,ok))return "AUDIO.BIN 缺失或无效";
        return NULL;
    }
    return inspect_banks(base,ok);
}
int lib_folder(const char *name)
{
    return folder_name(name);
}
static const char *probe(const char *folder,LibGame *item,int *ok)
{
    const char *name=strrchr(folder,'/');
    if(!name)name=strrchr(folder,'\\');
    name=name?name+1:folder;
    memset(item,0,sizeof *item);
    if(!folder_name(name) || strlen(folder)>=224)return "文件夹名无效或过长";
    strcpy(item->dir,name);
    const char *reason=inspect_path(folder,item,ok);
    return reason || item->game!=G2_CART?reason:inspect_stages(folder,item,ok);
}
int lib_probe(const char *folder,LibGame *item)
{
    return folder && *folder && item && !probe(folder,item,NULL);
}

const LibIssue *lib_issue(unsigned index)
{
    return index<current.invalid?&current.issues[index]:NULL;
}
void lib_clear_issues(void)
{
    free(current.issues);
    current.issues=NULL;
    current.invalid=0;
}
static int add_issue(struct index_set *s,const char *name,const char *reason)
{
    if(!(s->invalid%PAGE_GAMES)){
        if(s->invalid>INT_MAX/sizeof *s->issues-PAGE_GAMES)return 0;
        void *p=realloc(s->issues,(s->invalid+PAGE_GAMES)*sizeof *s->issues);
        if(!p)return 0;
        s->issues=p;
    }
    LibIssue *issue=&s->issues[s->invalid++];
    size_t n=strlen(name);
    if(n>=sizeof issue->dir){
        n=sizeof issue->dir-1;
        while(n && ((unsigned char)name[n]&0xc0)==0x80)n--;
    }
    memcpy(issue->dir,name,n);
    issue->dir[n]=0;
    issue->reason=reason;
    return 1;
}
static int by_dir(const void *a,const void *b)
{
    const LibGame *x=*(LibGame *const *)a,*y=*(LibGame *const *)b;
    return strcasecmp(x->dir,y->dir);
}
int lib_czl_name(const char *leaf)
{
    size_t n=strlen(leaf);
    return leaf[0]!='.' && n>4 && !strcasecmp(leaf+n-4,".czl");
}
int lib_has_packages(void){return current.has_packages;}

int lib_scan(const char *root,unsigned *invalid)
{
    char root_dir[160];
    struct index_set next={0};
    int ok=1;
    if(invalid)*invalid=0;
    if(!root || !*root || strlen(root)>=sizeof root_dir)return -1;
    strcpy(root_dir,root);
    size_t len=strlen(root_dir);
    while(len>1 && (root_dir[len-1]=='/' || root_dir[len-1]=='\\'))root_dir[--len]=0;
    DIR *d=opendir(root);
    if(!d)return -1;
    for(;;){
        errno=0;
        struct dirent *e=readdir(d);
        if(!e){
            if(errno)ok=0;
            break;
        }
        if(lib_progress && !lib_progress()){ok=0;break;}
        if(e->d_name[0]=='.')continue;
        char path[sizeof root_dir+256];
        int n=snprintf(path,sizeof path,"%s/%s",root_dir,e->d_name);
        if(n<0 || (size_t)n>=sizeof path){
            if(invalid && !add_issue(&next,e->d_name,"路径过长")){ok=0;break;}
            continue;
        }
        /* Avoid opening game.json under an archive. Directories named
         * *.czl remain ordinary games. Indexing by itself never installs. */
        if(lib_czl_name(e->d_name)){
            struct stat st;
            if(!scan_stat(path,&st,&ok) && S_ISREG(st.st_mode)){
                next.has_packages=true;
                continue;
            }
            if(!ok)break;
        }
        LibGame item;
        const char *reason=probe(path,&item,&ok);
        if(!ok)break;
        if(reason){
            struct stat st;
            if(invalid && !scan_stat(path,&st,&ok) && S_ISDIR(st.st_mode) &&
               !add_issue(&next,*item.path?item.path:e->d_name,reason)){ok=0;break;}
            if(!ok)break;
            continue;
        }
        if((size_t)n>=sizeof item.path || !append(&next,&item)){ok=0;break;}
        memcpy(next.items[next.count-1]->path,path,n+1);
    }
    if(closedir(d))ok=0;
    if(ok && next.count){
        next.order=malloc(next.count*sizeof *next.order);
        if(!next.order)ok=0;
    }
    if(!ok){release_index(&next);return -1;}
    if(next.count>1)qsort(next.items,next.count,sizeof *next.items,by_dir);
    int used=0,prev=0;
    for(int i=0;i<next.count;i++){
        LibGame *item=next.items[i];
        if(used && !strcasecmp(next.items[used-1]->dir,item->dir)){
            if(invalid && !add_issue(&next,item->dir,"目录名重复")){
                release_index(&next);
                return -1;
            }
            continue;
        }
        while(prev<current.count && strcasecmp(current.items[prev]->dir,item->dir)<0)prev++;
        item->added=prev==current.count || strcasecmp(current.items[prev]->dir,item->dir)!=0;
        next.order[used]=used;
        next.items[used++]=item;
    }
    next.count=used;
    release_index(&current);
    current=next;
    if(invalid)*invalid=current.invalid;
    return used;
}
#endif
