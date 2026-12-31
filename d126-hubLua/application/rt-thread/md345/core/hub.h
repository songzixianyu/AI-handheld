/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef D126_HUB_H
#define D126_HUB_H
#include "ui/md_view.h"
#include "services/storage/md_library.h"
#include "services/ota/hub_ota.h"
#include "drivers/input/md_keys.h"
#include <sys/stat.h>
static inline bool hub_exists(const char *path) { struct stat st; return stat(path,&st)==0; }
#define HUB_VERSION "1.0.0"
#define HUB_RELEASE HUB_VERSION
#define HUB_ELAPSED_MS(start) ((unsigned)((uint64_t)(rt_tick_t)(rt_tick_get()-(start))*1000u/RT_TICK_PER_SECOND))

enum hub_page { HUB_MENU, HUB_SEARCH, HUB_GAME, HUB_TRANSFER, HUB_SETTINGS, HUB_PROFILE,
    HUB_STORE, HUB_USB, HUB_USB_CONFIRM, HUB_EXIT_USB, HUB_RESULT, HUB_NETWORK,
    HUB_SAVED, HUB_FORGET, HUB_WIFI_OFF, HUB_SCAN, HUB_PASSWORD, HUB_REMOVE, HUB_CLEANUP, HUB_NO_CARD, HUB_IMPORT,
    HUB_STORE_ASK, HUB_STORE_CANCEL, HUB_OTA, HUB_ISSUES, HUB_USB_FAIL, HUB_AI, HUB_AI_EDIT, HUB_LANGUAGE, HUB_STORE_SEARCH, HUB_STORE_FILTER, HUB_STORE_START, HUB_DIAG, HUB_CZL, HUB_PAGE_COUNT };
void hub_page_set(enum hub_page page);
bool hub_store_take_launch(unsigned *game);
void hub_store_return(void);
bool hub_english(void);
void hub_language_load(void);
bool hub_language_set(bool english);
enum hub_menu { MENU_PROFILE, MENU_TRANSFER, MENU_NETWORK, MENU_STORE, MENU_AI, MENU_LANGUAGE, MENU_HELP, MENU_DIAG, MENU_REMOVE };
enum game_filter { ALL_GAMES, RECENT_GAMES, FAVORITE_GAMES, FILTER_COUNT };
enum { MENU_ROWS=5, HUB_KEY_COLS=16, STORE_LIST_W=171, STORE_INTRO_W=300, STORE_INTRO_ROWS=3 };
/* Widen only the store number column beyond three digits. */
static inline unsigned hub_store_inset(unsigned last)
{
    unsigned extra=0;
    for(;last>=1000;last/=10)extra+=12;
    return extra;
}
unsigned hub_next_char(const char **text);
/* Layout metrics come from the existing 18px masks. Cell size is also
 * used for fixed input positions, NOR glyph selection and scaled titles. */
struct hub_spacing { uint8_t advance; int8_t offset; };
extern const struct hub_spacing hub_ascii[95];
static inline int hub_cell_width(unsigned cp)
{
    if(cp==0x200b || cp==0xfeff || cp==0x200c || cp==0x200d || (cp>=0xfe00 && cp<=0xfe0f))return 0;
    return cp<128 || (cp>=0xc0 && cp<=0x024f)?12:18;
}
static inline int hub_char_width(unsigned cp)
{
    return cp>=32 && cp<=126 ? hub_ascii[cp-32].advance : hub_cell_width(cp);
}
static inline int text_width(const char *s)
{
    int w=0;
    while(*s)w+=hub_char_width(hub_next_char(&s));
    return w;
}

/* Up to one UTF-8 byte per four pixels: narrowest ASCII is 4px,
 * Latin accents use 12px and four-byte code points use 18px. */
#define HUB_LINE_BYTES(pixels) ((pixels)/4+1)
enum { AI_WIDTH=540, AI_ROWS=8 };
int hub_take(const char *text,char *chunk,int cap,int width);
unsigned ai_pages(void);
int hub_intro_take(const char *text,char *chunk,int cap);
void hub_filter(struct md_ui *ui);
void hub_played(struct md_ui *ui);
unsigned hub_game_at(unsigned index);
struct hub_state {
    enum hub_page page, parent;
    unsigned item, tab, cursor, count, pane, intro_line, intro_offset, title_shift;
    struct scan_result scan;
    char query[21], edit[21];
    unsigned shop_genre, shop_installed, shop_anchor;
    bool shop_popular;
    char replace_path[96], replace_title[100];
    char ota_shown[sizeof ota_version];
    unsigned matches, load_pct, ai_line;
    const char *loading;
    bool quick_scan, language_error, local_games;
    char password[64], ssid[33];
    bool show_key, fav_error, remove_extra, net_wait;
    enum { SCAN_ONLY, USB_PREPARING, USB_CHECKING, USB_FINISHED } usb_result;
    enum { PROBE_NONE, PROBE_SD, PROBE_WEB } probe;
};
unsigned hub_overlay(uint16_t *fb,const struct md_ui *ui);
extern struct hub_state hub;
static inline bool hub_update_prompt(void)
{
    return hub.parent==HUB_GAME || (hub.parent==HUB_RESULT && hub.usb_result==USB_FINISHED);
}
unsigned hub_menu_rows(void);
enum hub_menu hub_menu_action(unsigned row);
struct hub_device {
    const char *chip, *board, *runtime, *build;
    unsigned flash_mib, ram_mib;
    char system[24];
};
void hub_device_info(struct hub_device *info);
extern const char keyboard[];
bool hub_input(struct md_ui *ui,uint32_t pressed,bool *redraw);
void hub_draw(uint16_t *fb,const struct md_ui *ui);
bool hub_favorite(unsigned i);
bool hub_store_refreshable(void);
bool hub_account_paused(void);
int hub_profile_level(void);
bool hub_import(struct md_ui *ui,struct scan_result *result);
bool hub_czl_start(bool boot);
int hub_usb_start(void);
int hub_usb_stop(bool unattended);
int hub_ejected(void);
#endif
