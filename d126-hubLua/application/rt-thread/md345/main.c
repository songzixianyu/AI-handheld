/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "cart_io.h"
#include "cart.h"
#include "library.h"
#include "core/hub.h"
#include "pages/diagnostics/hub_diag.h"
#include "services/account/hub_account.h"
#include "services/ai/hub_ai.h"
#include "services/clock/hub_clock.h"
#include "drivers/power/hub_monitor.h"
#include "services/network/hub_wifi.h"
#include "services/store/store.h"
#include "config/api_endpoints.h"
#include "services/network/hub_http.h"
#include <string.h>
#include <rtthread.h>
#include <rtdevice.h>
#include <aic_core.h>
#include <aic_drv_de.h>
#include <aic_osal.h>
#include <aic_time.h>
#include <artinchip_fb.h>
#include "drivers/input/md_control.h"
#include "drivers/audio/md_audio.h"
#include "services/storage/md_storage.h"
#include "services/storage/czl_import.h"

#define VOLUME_KEYS (MD_KEY_VOL_UP | MD_KEY_VOL_DOWN)
#define FRAME_US 16667u

static struct md_ui ui = { .page = LIBRARY, .volume = 40, .meter = { .pct = -1, .minute = -1 } };
static int16_t pcm[GAME_FRAME_SAMPLES * 2] __attribute__((aligned(32)));
static struct aicfb_screeninfo fb;
static rt_device_t display;
static bool audio, audio_pending;
static unsigned frames, shown, reused, late;
static unsigned displayed_warning;
#ifdef RT_USING_FINSH
static volatile uint32_t test_key;
#endif
static const char *const pages[] = {"library", "help", "playing", "paused"};

#ifndef AIC_PAN_DISPLAY
#error md345 requires two display buffers
#endif

static struct rt_completion vblank;
static volatile bool flip_pending;

static uint32_t poll_keys(void)
{
    return ui.page==PLAYING ? md_keys_read() : md_keys_read_ui();
}

static void on_vblank(void *data)
{
    hub_display.vsync++;
    if(flip_pending){
        flip_pending=false;
        rt_completion_done(data);
    }
}

static int screen_init(void)
{
    display = rt_device_find("aicfb");                                                          //用rt接口找到屏幕设备
    if (!display || rt_device_control(display,AICFB_GET_SCREENINFO,&fb) != RT_EOK ||
        !fb.framebuffer || fb.width != 640 || fb.height != 480 || fb.stride != 1280 ||
        fb.format != MPP_FMT_RGB_565 || fb.smem_len != 480*1280)                                //用rt控制接口返回屏幕控制指针并校验屏幕信息
        return -RT_ERROR;
    de_register_vsync_cb(on_vblank,&vblank);
    return 0;
}

static bool game_front;

/* Use one snapshot for the redraw decision, clock and system strip. */
static bool refresh_meter(void)
{
    struct hub_meter old=ui.meter;
    ui.meter=hub_read_meter();
    return (hub.page==HUB_GAME && ui.meter.minute!=old.minute) ||
           ui.meter.pct!=old.pct || ui.meter.charging!=old.charging ||
           ui.meter.ap!=old.ap || ui.meter.signal!=old.signal;
}

static bool plain_game(void)
{
    return ui.page==PLAYING && !ui.show_volume && ui.notice==NOTICE_NONE && !hub.loading;
}

static bool present(struct hub_frame *sample)
{
    static int front;
    static bool flip_failed,sync_lost;
    game_front=false;
    /* PAN queues the new address. Only reuse the old front after VBlank.
     * After two missed refreshes, defer drawing until the IRQ returns. */
    if(flip_pending){
        if(sync_lost || rt_completion_wait(&vblank,rt_tick_from_millisecond(40))!=RT_EOK){
            if(!sync_lost)rt_kprintf("[hw] vsync timeout\n");
            sync_lost=true;
            if(sample)sample->clean=sample->pan=sample->copy;
            hub.ota_shown[0]=0;
            return false;
        }
        if(sample)sample->wait_us=(uint32_t)aic_get_time_us()-sample->copy;
    }
    sync_lost=false;
    int back = 1-front;
    uint16_t *out = (uint16_t *)(fb.framebuffer + back*fb.smem_len);
    if(ui.page==LIBRARY && hub.page!=HUB_GAME)hub_draw(out,&ui);
    else md_draw(out,&ui);
    unsigned warning=hub_overlay(out,&ui);
    if(sample)sample->clean=aic_get_time_us();
    aicos_dcache_clean_range((unsigned long *)out,fb.smem_len);
    if(sample)sample->pan=aic_get_time_us();
    if (rt_device_control(display,AICFB_PAN_DISPLAY,&back) == RT_EOK) {
        rt_completion_init(&vblank);
        flip_pending=true;
        front = back;
        hub_display.flips++;
        flip_failed=false;
        game_front=plain_game() && !warning;
        if(!!warning!=!!displayed_warning)
            rt_kprintf("[hw] low battery warning=%u\n",warning!=0);
        if(warning==HUB_POWER_DELAY)hub_shutdown_seconds(true);
        displayed_warning=warning;
        if(ui.page==LIBRARY && hub.page==HUB_PROFILE)account_presented();
    } else {
        hub.ota_shown[0]=0;
        if(!flip_failed)rt_kprintf("[md345] framebuffer flip failed\n");
        flip_failed=true;
        return false;
    }
    return true;
}

/* Only reuse a successfully presented, unobscured game frame. */
static void present_game(struct hub_frame *sample,bool redraw,bool catch_up)
{
    if(!redraw && game_front && plain_game() && !hub_shutdown_seconds(false)){
        /* Keep the 60 Hz simulation and PCM running on a slower panel.
         * A skipped change must be copied even if the next list is identical. */
        bool same=md_core_unchanged();
        if(same || (catch_up && flip_pending)){
            if(sample){
                sample->reused=same;
                sample->clean=sample->pan=sample->copy;
            }
            game_front=same;
            if(same)++reused;
            return;
        }
    }
    if(present(sample))++shown;
}

/* A new countdown may start while the first warning is still on screen. */
static unsigned warning_seconds(void)
{
    return hub_shutdown_seconds(displayed_warning==HUB_POWER_DELAY);
}

/* Keep the warning visible while the UI thread walks a slow card. */
static int scan_progress(void)
{
    unsigned seconds=warning_seconds();
    if(seconds!=displayed_warning)present(NULL);
    return seconds!=HUB_POWER_DUE;
}

/* On the UI thread. In-game stage changes leave B to the game. */
static int load_progress(const char *file,unsigned at,unsigned size)
{
    static uint64_t due;
    uint64_t now=aic_get_time_us();
    if(!scan_progress())return 0;
    if(ui.page==LIBRARY && (poll_keys()&MD_KEY_B))return 0;
    if(!hub.loading && size<512*1024 && strcmp(file,"MAIN.LUA"))return 1;
    if(hub.loading && !strcmp(hub.loading,file) && now<due)return 1;
    hub.loading=file;
    hub.load_pct=(uint64_t)at*100/size;
    present(NULL);
    due=now+150000;
    return 1;
}

static void start_audio(void)
{
    hub_frame_sample(NULL);
    audio = (md_audio_init(GAME_SAMPLE_RATE) == 0);
    if (audio) md_audio_volume(ui.volume);
}

static void stop_audio(void)
{
    if (audio) md_audio_deinit();
    audio = audio_pending = false;
}

/* Reuse this frame's PCM until the next step needs the buffer. */
static void submit_audio(bool due)
{
    audio_pending = !due && !md_audio_space();
    if (!audio_pending) md_audio_submit(pcm,GAME_FRAME_SAMPLES);
}

static void status(void)
{
    rt_kprintf("[md345] %s %s frames=%u shown=%u late=%u vol=%u audio=%u saves=%u reused=%u\n",
               pages[ui.page],library_path(ui.game)?"TF":"empty",frames,shown,late,ui.volume,
               (unsigned)audio,(unsigned)md_storage_ready(),reused);
}

static bool repeat_due(uint64_t *next, uint64_t now, bool first)
{
    if (!first && now<*next) return false;
    *next=now+(first?400000:120000);
    return true;
}

static uint32_t navigation_keys(void)
{
    if (ui.page==PAUSED) return MD_VERTICAL;
    if (ui.page!=LIBRARY) return 0;
    switch (hub.page) {
    case HUB_GAME: return MD_HORIZONTAL|MD_KEY_L2|MD_KEY_R2;
    case HUB_STORE_SEARCH:
    case HUB_AI_EDIT:
    case HUB_SEARCH:
    case HUB_PASSWORD: return MD_HORIZONTAL|MD_VERTICAL|MD_KEY_X;
    case HUB_AI: return MD_VERTICAL|MD_SCROLL;
    case HUB_ISSUES:
    case HUB_STORE_FILTER: return MD_VERTICAL|MD_HORIZONTAL;
    case HUB_LANGUAGE:
    case HUB_MENU:
    case HUB_SETTINGS:
    case HUB_TRANSFER:
    case HUB_SCAN:
    case HUB_SAVED: return MD_VERTICAL;
    case HUB_PROFILE: return HAS_PROFILE && !hub.pane?MD_VERTICAL:0;
    case HUB_STORE:
        if (store_state!=STORE_READY || store_dl==DL_WORK) return 0;
        return MD_VERTICAL|MD_SCROLL|(hub.pane?0:(MD_KEY_L1|MD_KEY_R1));
    default: return 0;
    }
}

static uint32_t navigation_press(uint32_t keys, uint32_t pressed, uint64_t now)
{
    static uint32_t held;
    static uint64_t next;
    /* Arm only a fresh, single navigation key. An action cancels the
     * previous hold so it cannot scroll the page it just opened. */
    uint32_t down=pressed & ~VOLUME_KEYS;
    if (down) held=(down & (down-1))?0:down;
    if (held) {
        /* A new batch can move the focused game during a sort. Keep
         * only the original physical direction, never queue repeated steps. */
        if (!down && ui.page==LIBRARY && hub.page==HUB_STORE && store_dl!=DL_WORK &&
            (held & (MD_VERTICAL|MD_SCROLL|MD_KEY_L1|MD_KEY_R1))) {
            held&=keys;
            if (store_state==STORE_IDLE || store_state==STORE_LOADING ||
                (store_state==STORE_READY && store.focus)) {
                if (next<now+120000) next=now+120000;
                return pressed;
            }
        }
        held&=keys & navigation_keys();
        if (held && repeat_due(&next,now,down!=0)) pressed|=held;
    }
    return pressed;
}

/* The installed game may not match the current favorites, recent or
 * search view. Rebuild the order after the store rescan before drawing
 * any loading frames, then restore that view on every path out. */
static struct {
    bool active;
    unsigned tab;
    char query[sizeof hub.query];
} store_origin;

static bool begin_store_game(void)
{
    unsigned game;
    if (ui.page!=LIBRARY || !hub_store_take_launch(&game)) return false;
    store_origin.active=true;
    store_origin.tab=hub.tab;
    memcpy(store_origin.query,hub.query,sizeof hub.query);
    hub.tab=ALL_GAMES;
    hub.query[0]=0;
    hub_filter(&ui);
    ui.game=game;
    return true;
}

static void close_game(void)
{
    /* Release the game heap before the store starts loading covers again. */
    md_core_close();
    ui.page=LIBRARY;
    ui.leave=false;
    if (store_origin.active) {
        store_origin.active=false;
        hub.tab=store_origin.tab;
        memcpy(hub.query,store_origin.query,sizeof hub.query);
        hub_filter(&ui);
        hub_store_return();
    }
    refresh_meter();
}

#ifdef RT_USING_FINSH
#include <finsh.h>
/* A short diagnostic tap goes through the main input loop. No RTOS shell
 * thread may invoke a core, audio or rendering function directly. */
static int md345(int argc, char **argv)
{
    static const struct { const char *name; uint32_t bit; } taps[] = {
        {"up",MD_KEY_UP},{"down",MD_KEY_DOWN},{"left",MD_KEY_LEFT},{"right",MD_KEY_RIGHT},
        {"a",MD_KEY_A},{"b",MD_KEY_B},{"x",MD_KEY_X},{"y",MD_KEY_Y},
        {"select",MD_KEY_SELECT},{"start",MD_KEY_START},
        {"vol+",MD_KEY_VOL_UP},{"vol-",MD_KEY_VOL_DOWN}
    };
    if (argc == 1) { status(); return 0; }
    if (argc == 2 && !test_key) {
        for (unsigned i=0; i<ARRAY_SIZE(taps); i++) {
            if (!strcmp(taps[i].name,argv[1])) {
                test_key=taps[i].bit;
                return 0;
            }
        }
    }
    rt_kprintf("md345 [up|down|left|right|a|b|x|y|start|select|vol+|vol-]\n");
    return -RT_EINVAL;
}
MSH_CMD_EXPORT(md345, Show MD status or tap one control);
#endif

/* Show the scan page before the first potentially slow card access. */
static bool boot_library(bool first_frame)
{
    hub.quick_scan=true;
    hub_page_set(HUB_IMPORT);
#ifdef AIC_HD35098_BACKLIGHT_LIMITED
    extern int hd350128_after_frame(void);
    rt_thread_mdelay(800);
#endif
    bool display_ok=present(NULL);
#ifdef AIC_HD35098_BACKLIGHT_LIMITED
    rt_thread_mdelay(100);
    if(!display_ok)display_ok=present(NULL);
    /* A late VBlank can defer the scan page after a valid initial PAN. */
    if((display_ok || first_frame) && hd350128_after_frame()){
        display_ok=false;
        rt_kprintf("[md345] backlight deferred start failed\n");
    }
#endif
    lib_progress=display_ok?scan_progress:NULL;
    library_scan(NULL);
    hub.quick_scan=false;
    hub_page_set(HUB_GAME);
    hub_filter(&ui);
    refresh_meter();
    return present(NULL) && display_ok;
}

int main(void)
{
    rt_kprintf("[D126 LUA " HUB_VERSION "] HOME WIFI USB-MSC TF\n");
#ifdef RT_USING_FINSH
    rt_kprintf("[hw] console=interactive\n");
#else
    rt_kprintf("[hw] console=log\n");
#endif
    if (screen_init()) {
        rt_kprintf("[md345] need 640x480 RGB565 double buffer\n");
        return -1;
    }
    bool first_frame=present(NULL);
    hub_monitor_start();
    refresh_meter();
    bool saves = md_storage_init();
    hub_language_load();
    hub_http_init();
    hub_wifi_start();
    hub_clock_start();
    bool keys_ok = md_keys_init() == 0;
    if(keys_ok)cart_progress=load_progress;
    enum md_notice base = !keys_ok ? NOTICE_KEYS : saves ? NOTICE_NONE : NOTICE_SAVE;
    ui.notice = base;
    bool display_ok=boot_library(first_frame);
    status();
    if(display_ok && keys_ok && saves)ota_boot();
    uint64_t next=0, repeat=0, hide_volume=0, hide_notice=0;
    uint32_t old=keys_ok?poll_keys():0, suppress=0, latched=0, test_volume=0;
    bool redraw=!display_ok;
    /* Confirm the boot slot before any potentially long card installation. */
    if(display_ok && keys_ok && hub_czl_start(true))redraw=!present(NULL);

    for (;;) {
        unsigned seconds=warning_seconds();
        if(displayed_warning!=seconds)redraw=true;
        if(seconds==HUB_POWER_DUE){
            /* Stop the microphone before the pulse train blocks key polling. */
            if(hub.page==HUB_AI)ai_keys(0,ui.volume);
            if(ota_busy)ota_low_power();
            if(hub.page==HUB_DIAG){hub_page_set(HUB_MENU);redraw=true;}
            if(!ota_busy && !hub_usb_active() && !store_busy() && !diag_link_sd_busy())hub_power_off();
        }
        uint64_t now=aic_get_time_us();
        uint32_t keys = keys_ok ? poll_keys() : 0;
#ifdef RT_USING_FINSH
        if (test_key) {
            static uint64_t tap_end;
            if (!tap_end) tap_end=now+90000;
            if (now<tap_end) keys |= test_key;
            else { test_key=0; tap_end=0; }
        }
#endif

        uint32_t pressed=keys & ~old;
        old=keys;
        /* A key held across cutoff and reconnection needs a fresh press. */
        if(seconds==HUB_POWER_DUE){
            if(hub.page==HUB_AI || (hub.page==HUB_MENU && hub_menu_action(hub.item)==MENU_AI))pressed&=~MD_KEY_A;
            if(hub.page==HUB_AI_EDIT)pressed&=~MD_KEY_START;
        }
        suppress &= keys;
        bool testing_keys=hub.page==HUB_DIAG;
        /* Do not leak a held test press into the real volume controls. */
        test_volume=testing_keys?(keys & VOLUME_KEYS):(test_volume & keys);
        if (!test_volume && (keys & VOLUME_KEYS) && repeat_due(&repeat,now,(pressed & VOLUME_KEYS)!=0)) {
            if ((keys & VOLUME_KEYS)==MD_KEY_VOL_UP && ui.volume<100) ui.volume+=10;
            if ((keys & VOLUME_KEYS)==MD_KEY_VOL_DOWN && ui.volume>0) ui.volume-=10;
            if (audio) md_audio_volume(ui.volume);
            ui.show_volume=true;
            hide_volume=now+1100000;
            redraw=true;
        }
        if (ui.show_volume && now>=hide_volume) { ui.show_volume=false; redraw=true; }
        if (hide_notice && now>=hide_notice) {
            ui.notice=ui.page==LIBRARY ? base : NOTICE_NONE;
            hide_notice=0;
            redraw=true;
        }

        store_poll();
        if(ota_boot_poll(ui.page==LIBRARY && hub.page==HUB_GAME && !keys)){
            hub.parent=HUB_GAME;
            hub_page_set(HUB_OTA);
            redraw=true;
        }
        if(ui.page==LIBRARY && account_poll(now) && hub.page==HUB_PROFILE)redraw=true;
        if(ui.page==LIBRARY && refresh_meter())redraw=true;
        if(hub.page==HUB_AI)ai_keys(keys,ui.volume);
        pressed=navigation_press(keys,pressed,now);
        bool importing=hub.page==HUB_IMPORT ||
                       (hub.page==HUB_CZL && (czl.phase==CZL_WORK || pressed));
        bool handled=hub_input(&ui,pressed,&redraw);
        bool launch=handled && begin_store_game();
        if(handled && !launch){
            if(redraw)redraw=!present(NULL);
            /* A key held during the card scan must not confirm the next page. */
            if(importing && hub.page!=HUB_IMPORT && keys_ok)old=poll_keys();
            rt_thread_mdelay(hub.page==HUB_DIAG && diag_ui.playing?5:15);
            continue;
        }
        bool startup=ui.page==PAUSED && ui.saves.startup;
        enum md_action action=launch ? LAUNCH : md_press(&ui,pressed);
        if (action!=NONE) {
            redraw=true;
            ui.show_volume=false;
            ui.notice=ui.page==LIBRARY ? base : NOTICE_NONE;
            hide_notice=0;
            if (action!=REDRAW) { suppress=keys; latched=0; }
            if(action==SLOT_ACTION){
                enum md_save_op op=ui.saves.confirm;
                action=md_saves_apply(&ui,seconds!=HUB_POWER_DUE);
                hub.loading=NULL;
                rt_kprintf("[game] save op=%u rc=%d\n",(unsigned)op,ui.saves.result);
                if(!cart_ok()){
                    action=EXIT_GAME;
                    ui.page=LIBRARY;
                    ui.notice=NOTICE_LOAD;
                    hide_notice=aic_get_time_us()+4000000;
                }else if(action==RESUME)md_core_restored();
                else if(action==EXIT_GAME)ui.notice=base;
            }
            if (action==LAUNCH) {
                ui.notice=NOTICE_LOADING;
                present(NULL);
                library_font_close(false);
                uint64_t start=aic_get_time_us();
                int rc=md_core_open(ui.game);
                rt_kprintf("[game] open rc=%d ms=%u %s\n",rc,
                           (unsigned)((aic_get_time_us()-start)/1000),rc?cart_problem():"");
                hub.loading=NULL;
                ui.notice=NOTICE_NONE;
                if (rc!=0) {
                    close_game();
                    ui.notice=NOTICE_LOAD;
                    hide_notice=aic_get_time_us()+4000000;
                } else {
                    frames=shown=reused=late=0;
                    md_saves_open(&ui);
                    if(ui.page==PLAYING){
                        hub_played(&ui);
                        start_audio();
                    }
                    next=aic_get_time_us();
                }
            } else if (action==PAUSE) {
                stop_audio();
                md_saves_pause(&ui,seconds!=HUB_POWER_DUE);
            } else if (action==RESUME) {
                if(startup)hub_played(&ui);
                library_font_close(false);
                start_audio();
                next=aic_get_time_us();
            } else if (action==EXIT_GAME) {
                close_game();
            }
            /* Disk I/O can outlive the press. Never replay its stale edge or
             * a different key held at the end of a modal action. */
            if(keys_ok && (action!=REDRAW || ui.page==PAUSED)){
                if(action!=REDRAW)navigation_press(0,0,now);
                keys=old=suppress=poll_keys();
                pressed=latched=0;
            }
            now=aic_get_time_us();
            if (ui.page==PLAYING && !audio) {
                ui.notice=NOTICE_AUDIO;
                hide_notice=now+1800000;
            }
            if(action!=REDRAW)status();
        }
        if (ui.page!=PLAYING) {
            if(redraw)redraw=!present(NULL);
            rt_thread_mdelay(6);
            continue;
        }

        latched |= pressed & ~suppress;
        if (audio_pending) submit_audio(now>=next);
        if (now<next) {
            unsigned ms=(unsigned)((next-now+999)/1000);
            rt_thread_mdelay(ms>5?5:ms);
            continue;
        }
        bool catch_up=now-next>=FRAME_US/2;
        if (now-next>=FRAME_US) { next=now; ++late; }
        next+=FRAME_US;
        struct hub_frame timing={0},*sample=hub_monitor_enabled()?&timing:NULL;
        if(sample)sample->start=aic_get_time_us();
        bool drawn=md_core_step((keys & ~suppress) | latched,audio ? pcm : NULL,sample);
        hub.loading=NULL;
        latched=0;
        if (!drawn) {
            rt_kprintf("[game] frame failed at=%u %s\n",frames,cart_problem());
            stop_audio();
            close_game();
            if(keys_ok)old=suppress=poll_keys();
            ui.show_volume=false;
            ui.notice=NOTICE_LOAD;
            hide_notice=aic_get_time_us()+4000000;
            redraw=true;
            continue;
        }
        ++frames;
        if(sample)sample->audio=aic_get_time_us();
        if (audio) submit_audio(false);
        if(md_saves_tick(&ui,now,seconds!=HUB_POWER_DUE)){
            if(ui.saves.result!=SAVE_OK){
                rt_kprintf("[game] checkpoint rc=%d\n",ui.saves.result);
                ui.notice=NOTICE_AUTO;
                hide_notice=aic_get_time_us()+2300000;
                redraw=true;
            }
        }
        if(sample)sample->copy=aic_get_time_us();
        present_game(sample,redraw,catch_up);
        redraw=false;
        if(sample){
            sample->end=sample->reused?sample->copy:aic_get_time_us();
            hub_frame_sample(sample);
        }
        /* Leave CPU time to the save worker and serial shell even on overload. */
        if ((frames & 7u)==0 && aic_get_time_us()>=next) rt_thread_mdelay(1);
    }
}
