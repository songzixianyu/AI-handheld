/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "core/hub_input.h"
#include "library.h"
#include "pages/diagnostics/hub_diag.h"
#include "drivers/power/hub_monitor.h"
#include "services/store/store.h"
#include "services/storage/czl_import.h"
#include <rtthread.h>

static unsigned previous_status;

/* An unattended USB export would keep a pending shutdown waiting for eject. */
bool hub_update_usb_wait(void)
{
    bool previous=hub.net_wait;
    hub.net_wait=store_busy() || ota_busy || diag_link_sd_busy() || hub_shutdown_seconds(false);
    return previous!=hub.net_wait;
}

/* A scan interrupted by the power deadline resumes when power returns. */
static enum hub_page scan_failed(void)
{
    return hub_shutdown_seconds(false)==HUB_POWER_DUE?HUB_IMPORT:HUB_NO_CARD;
}

/* Consume the USB prompt before opening it so B returns to the summary. */
static bool transfer_update(void)
{
    if(hub.probe || ota_busy)return false;
    if(hub.usb_result==USB_CHECKING){
        hub.usb_result=USB_FINISHED;
        if(!ota_should_prompt())return true;
    }
    if(!ota_online && ota_state==OTA_AVAILABLE){
        hub.parent=HUB_RESULT;
        hub_page_set(HUB_OTA);
    }
    return true;
}

bool hub_czl_start(bool boot)
{
    if(!czl_begin(boot))return false;
    hub_page_set(HUB_CZL);
    return true;
}

static void show_result(bool indexed)
{
    if(!indexed && (hub.usb_result==SCAN_ONLY || !library_ready() ||
                    hub_shutdown_seconds(false)==HUB_POWER_DUE)){
        hub_page_set(scan_failed());
        return;
    }
    hub_page_set(HUB_RESULT);
    hub_probe_update(false);
    if(hub.usb_result==USB_CHECKING)transfer_update();
}

static void finish_packages(struct md_ui *ui)
{
    /* Include loose folders and packages from the same USB transfer.
     * The second scan compares against the first scan, not the old card. */
    struct scan_result before=hub.scan;
    bool ok=hub_import(ui,&hub.scan);
    if(czl.boot){
        if(ok && hub.scan.added)ui->game=hub.scan.first;
        lib_clear_issues();
        hub_page_set(HUB_GAME);
        return;
    }
    if(ok && before.added<=hub.scan.existing){
        if(!hub.scan.added && before.added)hub.scan.first=before.first;
        hub.scan.added+=before.added;
        hub.scan.existing-=before.added;
    }
    show_result(ok);
}

void hub_transfer_input(struct md_ui *ui,uint32_t k,bool *redraw)
{
    bool a=(k&MD_KEY_A)!=0,b=(k&MD_KEY_B)!=0;
    int d=hub_vertical_step(k);
    if(!d && hub.page==HUB_ISSUES)d=hub_horizontal_step(k);
    /* At cutoff only reclaim a volume that was never used or was ejected. */
    if((hub.page==HUB_USB || hub.page==HUB_EXIT_USB) &&
       hub_shutdown_seconds(false)==HUB_POWER_DUE && !hub_usb_stop(true)){
        rt_kprintf("[usb] stop auto=1\n");
        hub.usb_result=USB_CHECKING;
        hub_page_set(HUB_IMPORT);
        *redraw=true;
    }
    switch(hub.page){
    case HUB_TRANSFER:
        hub.item=hub_wrap(hub.item,d,2);
        if(b){hub_page_set(hub.local_games?HUB_GAME:HUB_MENU);hub_filter(ui);}
        else if(a){
            hub.usb_result=hub.item?SCAN_ONLY:USB_PREPARING;
            hub_page_set(HUB_IMPORT);
        }
        break;
    case HUB_USB_CONFIRM:
        if(b)hub_page_set(HUB_TRANSFER);
        else if(hub_update_usb_wait())*redraw=true;
        else if(a && !hub.net_wait){
            /* Closing files and unmounting a slow card can span a new warning. */
            int rc=-1;
            if(library_release() && !hub_update_usb_wait())rc=hub_usb_start();
            rt_kprintf("[usb] start rc=%d\n",rc);
            if(rc){
                bool ok=hub_import(ui,NULL);
                hub_page_set(!ok?scan_failed():hub.net_wait?HUB_USB_CONFIRM:HUB_USB_FAIL);
            }else{
                previous_status=0;
                hub_page_set(HUB_USB);
            }
        }
        break;
    case HUB_USB:
        if(previous_status!=hub_ejected()){previous_status=hub_ejected();*redraw=true;}
        if(b){
            if(!previous_status)hub_page_set(HUB_EXIT_USB);
            else hub_page_set(HUB_IMPORT);
        }
        break;
    case HUB_EXIT_USB:
        if(b)hub_page_set(HUB_USB);
        else if(a)hub_page_set(HUB_IMPORT);
        break;
    case HUB_IMPORT:{
        /* Keep the exit request while MSC waits for the last I/O to settle. */
        if(hub_usb_active()){
            if(b){hub_page_set(HUB_USB);break;}
            if(hub_usb_stop(false))break;
            rt_kprintf("[usb] stop auto=0\n");
            hub.usb_result=USB_CHECKING;
        }else if(b && hub.usb_result!=USB_CHECKING){
            hub_page_set(hub.quick_scan?HUB_GAME:HUB_TRANSFER);
            break;
        }
        if(hub_shutdown_seconds(false)==HUB_POWER_DUE)break;
        bool prepare=hub.usb_result==USB_PREPARING;
        /* Keep a best-effort baseline for the transfer summary. A bad Games
         * directory must not block USB repair or the independent root OTA file.
         * A failed mount or interrupted power-down still needs a real retry. */
        bool indexed=hub_import(ui,prepare?NULL:&hub.scan);
        if(prepare){
            if(!indexed && (!library_ready() || hub_shutdown_seconds(false)==HUB_POWER_DUE))
                hub_page_set(scan_failed());
            else{
                ota_boot_cancel();
                hub_page_set(HUB_USB_CONFIRM);
            }
        }else if(!indexed || !hub_czl_start(false))show_result(indexed);
        *redraw=true;
        break;
    }
    case HUB_CZL:
        if(hub_usb_active() || store_busy() || store_scanning() || diag_link_sd_busy() ||
           ota_busy || hub_shutdown_seconds(false))break;
        if(czl.phase!=CZL_WORK && !a && !b)break;
        if(!czl_step(a,b && czl.phase!=CZL_WORK))finish_packages(ui);
        *redraw=true;
        break;
    case HUB_RESULT:{
        bool checking=hub.usb_result==USB_CHECKING;
        bool leave=b || (a && !checking);
        if(leave)hub.probe=PROBE_NONE;
        if(hub.probe && !ota_busy){hub_probe_update(false);*redraw=true;}
        if(ota_busy && ota_state==OTA_SCAN)ota_watch(leave);
        if(hub_status_changed(ota_state))*redraw=true;
        if(leave)lib_clear_issues();
        if(b){
            hub.usb_result=SCAN_ONLY;
            hub_page_set(hub.quick_scan?HUB_GAME:HUB_TRANSFER);
        }else if(!checking && !a && (k&MD_KEY_Y) && hub.scan.invalid){
            hub_page_set(HUB_ISSUES);
        }else if(checking || (!a && (k&MD_KEY_X))){
            if(transfer_update())*redraw=true;
        }else if(a && !library_scanned()){
            hub.usb_result=USB_CHECKING;
            hub_page_set(HUB_IMPORT);
        }else if(a){
            hub.query[0]=0;
            hub.tab=ALL_GAMES;
            if(hub.scan.added)ui->game=hub.scan.first;
            hub_filter(ui);
            hub_page_set(HUB_GAME);
        }
        break;
    }
    case HUB_ISSUES:
        if(ota_busy && ota_state==OTA_SCAN)ota_watch(false);
        if(b)hub_page_set(HUB_RESULT);
        else if(d && hub.scan.invalid){
            if(!(k&MD_VERTICAL)){
                unsigned pages=(hub.scan.invalid+MENU_ROWS-1)/MENU_ROWS;
                hub.item=hub_wrap(hub.item/MENU_ROWS,d,pages)*MENU_ROWS;
            }else hub.item=hub_wrap(hub.item,d,hub.scan.invalid);
        }
        break;
    case HUB_USB_FAIL:
        if(b)hub_page_set(HUB_TRANSFER);
        else if(a)hub_page_set(HUB_USB_CONFIRM);
        break;
    case HUB_NO_CARD:
        if(b)hub_page_set(hub.quick_scan?HUB_GAME:HUB_TRANSFER);
        else if(a)hub_page_set(HUB_IMPORT);
        break;
    default: break;
    }
}
