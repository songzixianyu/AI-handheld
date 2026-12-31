/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "services/network/hub_retry.h"
#include "services/account/hub_avatar.h"
#include "pages/diagnostics/hub_diag.h"

/* Keep all views private to md_view.c. Shared drawing helpers come first. */
#include "ui/hub_widgets.inc"
#include "ui/network_status.inc"
#include "ui/keyboard_view.inc"
#include "ui/hub_overlay.inc"
#include "pages/library/save_view.inc"
#include "pages/library/library_view.inc"
#include "pages/settings/settings_view.inc"
#include "pages/profile/profile_view.inc"
#include "pages/assistant/assistant_view.inc"
#include "pages/network/network_view.inc"
#include "pages/ota/ota_view.inc"
#include "pages/transfer/transfer_view.inc"
#include "pages/store/store_view.inc"
#include "pages/diagnostics/hub_diag_view.inc"

void hub_draw(uint16_t *fb,const struct md_ui *ui)
{
    dst=fb;
    switch(hub.page){
    case HUB_MENU:menu_view(ui);break;
    case HUB_DIAG:diag_test_view(ui);break;
    case HUB_LANGUAGE:language_view();break;
    case HUB_OTA:ota_view();break;
    case HUB_PROFILE:profile_view();break;
    case HUB_NETWORK:network_view();break;
    case HUB_AI:ai_view();break;
    case HUB_STORE_FILTER:shop_filter_view();break;
    case HUB_STORE_START:shop_start_view();break;
    case HUB_STORE_SEARCH:
    case HUB_AI_EDIT:
    case HUB_SEARCH:
    case HUB_PASSWORD:keyboard_view();break;
    case HUB_TRANSFER:transfer_view();break;
    case HUB_CZL:czl_view();break;
    case HUB_SETTINGS:wifi_settings_view();break;
    case HUB_WIFI_OFF:wifi_off_view();break;
    case HUB_FORGET:wifi_forget_view();break;
    case HUB_SAVED:
    case HUB_SCAN:wifi_list_view();break;
    case HUB_STORE:shop_view(ui);break;
    case HUB_STORE_ASK:shop_replace_view();break;
    case HUB_STORE_CANCEL:shop_cancel_view();break;
    case HUB_USB_CONFIRM:usb_confirm_view();break;
    case HUB_EXIT_USB:usb_exit_view();break;
    case HUB_USB:usb_view();break;
    case HUB_ISSUES:issues_view();break;
    case HUB_USB_FAIL:usb_fail_view();break;
    case HUB_RESULT:result_view();break;
    case HUB_REMOVE:remove_view(ui);break;
    case HUB_CLEANUP:cleanup_view();break;
    default:transfer_progress_view();break;
    }
}
