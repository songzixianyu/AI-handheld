/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "core/hub_input.h"
#include "pages/diagnostics/hub_diag.h"
#include "services/clock/hub_clock.h"
#include "services/network/hub_wifi.h"
#include "services/store/store.h"
#include "config/api_endpoints.h"

struct hub_state hub={.page=HUB_GAME};

bool hub_account_paused(void)
{
    return ota_busy || store_busy() || hub.page==HUB_DIAG || hub.page==HUB_AI || hub.page==HUB_AI_EDIT ||
           hub.page==HUB_OTA || hub.page==HUB_USB || hub.page==HUB_STORE ||
           hub.page==HUB_STORE_SEARCH || hub.page==HUB_STORE_FILTER || hub.page==HUB_STORE_START ||
           hub.page==HUB_STORE_ASK || hub.page==HUB_STORE_CANCEL;
}

static unsigned focus[HUB_PAGE_COUNT],last_update;

static bool list_page(enum hub_page p)
{
    return p==HUB_MENU || p==HUB_PROFILE || p==HUB_TRANSFER || p==HUB_SETTINGS ||
           p==HUB_SAVED || p==HUB_SCAN || p==HUB_STORE;
}

enum hub_menu hub_menu_focus(void)
{
    return hub_menu_action(focus[HUB_MENU]);
}

/* Reset on every transition, even if a second operation has the same status. */
bool hub_status_changed(unsigned token)
{
    if(last_update==token)return false;
    last_update=token;
    return true;
}

void hub_page_set(enum hub_page p)
{
    if(hub.page==HUB_DIAG)hub_diag_leave();
    if(hub.page==HUB_STORE)hub.shop_anchor=hub.item;
    if(list_page(hub.page))focus[hub.page]=hub.item;
    hub.page=p;
    hub.ota_shown[0]=0;
    hub.remove_extra=false;
    hub.item=list_page(p)?focus[p]:0;
    if(p==HUB_PROFILE && !HAS_PROFILE)hub.item=1; /* firmware */
    if(p==HUB_MENU){
        hub.local_games=false;
        if(hub.item>=hub_menu_rows())hub.item=hub_menu_rows()-1;
    }
    if(p==HUB_STORE_ASK || p==HUB_STORE_CANCEL)hub.item=focus[HUB_STORE];
    if(p==HUB_USB_CONFIRM)hub_update_usb_wait();
    last_update=~0u;
    hub.fav_error=false;
}

bool hub_input(struct md_ui *ui,uint32_t k,bool *redraw)
{
    if(ui->page!=LIBRARY)return false;
    if(hub.page==HUB_DIAG){
        if(hub_diag_tick(ui->volume,redraw)){
            hub_page_set(HUB_MENU);
            *redraw=true;
        }
        return true;
    }
    k&=~(MD_KEY_L3|MD_KEY_R3);
    if(hub.page!=HUB_STORE && hub.page!=HUB_AI)k&=~MD_SCROLL;
    /* Never commit an action to a row while moving focus. */
    if(k&MD_KEY_B)k=MD_KEY_B;
    else if(k&(MD_HORIZONTAL|MD_VERTICAL|MD_SCROLL))
        k&=MD_HORIZONTAL|MD_VERTICAL|MD_SCROLL;
    else if(k&(MD_KEY_L1|MD_KEY_R1|MD_KEY_L2|MD_KEY_R2))
        k&=MD_KEY_L1|MD_KEY_R1|MD_KEY_L2|MD_KEY_R2;
    if(hub.page==HUB_STORE_SEARCH || hub.page==HUB_STORE_FILTER)
        hub_store_edit_poll(redraw);
    if(k && !(k&(MD_KEY_VOL_UP|MD_KEY_VOL_DOWN)))ui->show_volume=false;
    if(hub.page==HUB_GAME)return hub_library_input(ui,k,redraw);
    if(k)*redraw=true;
    if(hub.page==HUB_SETTINGS || hub.page==HUB_STORE){
        static enum hub_clock_error clock_error;
        static enum transfer_state wifi_error;
        static bool connected;
        enum hub_clock_error clock=hub_clock_error();
        enum transfer_state wifi=hub_wifi_error();
        bool online=hub_connected();
        if(clock_error!=clock || wifi_error!=wifi || connected!=online)*redraw=true;
        clock_error=clock;
        wifi_error=wifi;
        connected=online;
    }
    switch(hub.page){
    case HUB_MENU: case HUB_LANGUAGE:
        hub_menu_input(ui,k);
        break;
    case HUB_AI:
        hub_ai_input(k,redraw);
        break;
    case HUB_OTA:
        hub_ota_input(k,redraw);
        break;
    case HUB_PROFILE:
        hub_profile_input(k);
        break;
    case HUB_STORE: case HUB_STORE_ASK: case HUB_STORE_CANCEL:
    case HUB_STORE_FILTER: case HUB_STORE_START:
        hub_store_input(ui,k,redraw);
        break;
    case HUB_SETTINGS: case HUB_WIFI_OFF: case HUB_SAVED: case HUB_FORGET:
    case HUB_NETWORK: case HUB_SCAN:
        hub_wifi_input(ui,k,redraw);
        break;
    case HUB_TRANSFER: case HUB_USB_CONFIRM: case HUB_USB: case HUB_EXIT_USB:
    case HUB_IMPORT: case HUB_CZL: case HUB_RESULT: case HUB_ISSUES: case HUB_USB_FAIL: case HUB_NO_CARD:
        hub_transfer_input(ui,k,redraw);
        break;
    case HUB_AI_EDIT: case HUB_STORE_SEARCH: case HUB_SEARCH: case HUB_PASSWORD:
        hub_keyboard_input(ui,k);
        break;
    case HUB_REMOVE: case HUB_CLEANUP:
        hub_remove_input(ui,k);
        break;
    default: break;
    }
    return true;
}
