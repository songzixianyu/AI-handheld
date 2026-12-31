#ifndef GAME2D_LIBRARY_H
#define GAME2D_LIBRARY_H
#ifdef GA_SD_PACKAGE
/* Keep the original package engine IDs. */
enum g2_game { G2_GALE = 3, G2_CART = 4 };

typedef struct {
    char dir[64];
    char name[64];
    char path[96];
    int added;
    int game;
} LibGame;

/* Optional UI-thread hook. Returning zero discards the incomplete index. */
extern int (*lib_progress)(void);
/* Returns valid folder count or -1 on directory or allocation error. */
int lib_scan(const char *root,unsigned *invalid);
int lib_czl_name(const char *leaf);
int lib_has_packages(void);
typedef struct { char dir[76]; const char *reason; } LibIssue;
const LibIssue *lib_issue(unsigned index);
void lib_clear_issues(void);
int lib_count(void);
unsigned *lib_filter_order(void);
int lib_stage(const char *name);
const LibGame *lib_get(int index);
int lib_path(int index,char *dest,unsigned cap);
int lib_folder(const char *name);
enum { LIB_DIR_OK, LIB_DIR_EXTRA, LIB_DIR_ERROR };
enum { LIB_REMOVE, LIB_CHECK_FLAT, LIB_CHECK_GAME, LIB_DISCARD_TEMP };
int lib_clean_dir(const char *path,int mode);
int lib_asset_set(unsigned mask,int staged);
unsigned lib_asset(const char *name,unsigned size);
int lib_probe(const char *folder,LibGame *item);

#endif
#endif
