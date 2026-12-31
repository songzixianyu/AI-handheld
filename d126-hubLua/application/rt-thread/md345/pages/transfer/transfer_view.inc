/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "services/storage/czl_import.h"

static const char *czl_problem(void)
{
    switch(czl.error){
    case DL_HASH:return tr("游戏包校验失败","Game checksum failed");
    case DL_FULL:return tr("存储卡空间不足","SD card full");
    case DL_RANGE:return tr("单个文件过大","File too large");
    case DL_FORMAT:return tr("请检查包格式及原文件名","Check the format and original file name");
    case DL_EXTRA:return tr("同名目录受保护","Existing folder protected");
    case DL_BACKUP:return tr("请检查 Games/.CZLOLD 备份","Check Games/.CZLOLD");
    case DL_RESCAN:return tr("已安装，原包未能删除","Installed, could not remove the package");
    default:return tr("请检查存储卡及剩余空间","Check SD card and space");
    }
}

static void czl_view(void)
{
    bool ask=czl.phase==CZL_ASK,report=czl.phase==CZL_REPORT;
    char line[80];
    hub_header(&t_czl_title);
    if(report)snprintf(line,sizeof line,tr("已安装 %u 个，保留 %u 个异常包","Installed %u, kept %u with errors"),
                       czl.installed,czl.failed);
    else snprintf(line,sizeof line,"CZL   %u / %u",czl.done+1,czl.total);
    hub_message(line,320,119,report?HONEY:DIM);
    menu_card(28,151,584,154,false);
    const char *name=report?czl.problem:czl.file;
    /* Even a 63-character ID must be unambiguous before a replacement. */
    int y=(text_width(name)<=536?228:211)-(ask?22:0);
    while(*name && y<299){
        int n=hub_take(name,line,sizeof line,536);
        if(n<=0)break;
        hub_message(line,320,y,MINT);
        y+=35;
        name+=n;
    }
    if(ask){
        char path[96];
        const char *title=store_path(czl.file,path,sizeof path)?library_name(library_find(path)):NULL;
        strip(52,249,536,LINE);
        hub_label(52,276,tr("原游戏","Current game"),DIM,148);
        hub_label(210,276,title?title:tr("未收录到游戏库","Not in library"),ICE,376);
        centered(&t_hub_store_reask,320,337,HONEY);
        hub_message(tr("跳过将保留原游戏和安装包","Skip to keep the current game and package"),320,380,DIM);
        const struct footer_item items[]={{&t_b,&t_czl_skip},{&t_a,&t_confirm}};
        draw_footer(items,2);
    }else if(report){
        hub_message(czl_problem(),320,350,HONEY);
        hub_footer(false,&t_confirm);
    }else{
        hub_message(tr("正在安装，请勿拔卡或关机","Installing. Keep the card in and power on."),320,350,ICE);
    }
}

static void transfer_view(void)
{
    hub_header(&t_hub_transfer);
    menu_option(0,&t_hub_usb_row,"USB");
    menu_option(1,&t_hub_tf,"TF");
    hub_footer(true,&t_hub_enter);
}

static void usb_paths(void)
{
    menu_card(28,201,584,133,false);
    label(&t_hub_usb_in,56,231,ICE);
    int path_x=56+label_width(&t_hub_usb_in)+12;
    ui_text(path_x,231,"/Games/",MINT);
    label(&t_hub_usb_mkdir,path_x+text_width("/Games/")+12,231,ICE);
    label(&t_hub_usb_put,56,265,DIM);
    label(&t_hub_usb_ota,56,303,ICE);
    ui_text(56+label_width(&t_hub_usb_ota)+12,303,"/ota.cpio",MINT);
}

static void usb_confirm_view(void)
{
    hub_header(&t_hub_usb);
    centered(&t_hub_usbwarn,320,120,HONEY);
    centered(&t_hub_usbtip,320,166,ICE);
    usb_paths();
    if(hub.net_wait){
        if(hub_shutdown_seconds(false))hub_message(tr("电量过低，接电后可开启传输","Plug in to start USB transfer"),320,360,HONEY);
        else centered(&t_hub_usb_wait,320,360,HONEY);
        hub_footer(false,NULL);
    }else hub_footer(false,&t_hub_ready);
}

static void usb_exit_view(void)
{
    hub_header(&t_hub_usb);
    centered(&t_hub_eject,320,192,HONEY);
    centered(&t_hub_exitusb,320,260,ICE);
    hub_footer(false,&t_hub_stop);
}

static void usb_view(void)
{
    hub_header(&t_hub_usb);
    centered(&t_hub_usbgo,320,135,MINT);
    usb_paths();
    centered(hub_ejected()?&t_hub_ejected:&t_hub_eject,320,386,HONEY);
    hub_footer(false,NULL);
}

static void usb_fail_view(void)
{
    hub_header(&t_hub_usb);
    centered(&t_usb_failed,320,222,HONEY);
    hub_footer(false,&t_hub_retry);
}

static void transfer_progress_view(void)
{
    hub_header(hub.quick_scan?&t_games_title:&t_hub_transfer);
    centered(hub.page==HUB_IMPORT?&t_hub_importing:card_error(),320,222,HONEY);
    if(hub.page==HUB_NO_CARD)hub_footer(false,&t_hub_retry);
    else if(hub_usb_active())hub_footer(false,NULL);
}

static void result_view(void)
{
    const struct scan_result *r=&hub.scan;
    const struct label *rows[]={&t_hub_added,&t_hub_existing,&t_hub_invalid,&t_hub_valid};
    unsigned counts[]={r->added,r->existing,r->invalid,r->added+r->existing};
    enum ota_state state=hub.probe?OTA_SCAN:ota_state;
    bool ready=state==OTA_AVAILABLE;
    hub_header(hub.usb_result?&t_hub_usb_done:&t_hub_summary);
    if(hub.usb_result==USB_CHECKING){
        centered(&t_ota_scan,320,229,ICE);
        hub_footer(false,NULL);
        return;
    }
    menu_card(28,92,584,164,false);
    label(&t_summary_games,54,124,ICE);
    ui_text(584-text_width("/Games/"),126,"/Games/",DIM);
    strip(52,153,536,LINE);
    bool indexed=library_scanned();
    if(!indexed)centered(&t_scan_failed,320,203,HONEY);
    else for(int i=0;i<4;i++){
        int x=i%2?342:54,y=183+42*(i/2);
        char line[16];
        snprintf(line,sizeof line,"%u",counts[i]);
        label(rows[i],x,y,DIM);
        ui_text(x+240-text_width(line),y,line,!counts[i]?DIM:i==2?HONEY:i?ICE:MINT);
    }
    menu_card(28,268,584,132,false);
    label(&t_sd_update,54,300,ICE);
    ui_text(584-text_width("/ota.cpio"),302,"/ota.cpio",DIM);
    strip(52,326,536,LINE);
    const struct label *msg=ready?&t_hub_ota_ready:state==OTA_MISSING?&t_hub_ota_absent:ota_message(state);
    label(msg,54,363,ready?MINT:state==OTA_MISSING || state==OTA_SCAN?DIM:HONEY);
    if(ready || state==OTA_SAME || state==OTA_OLDER){
        char version[36];
        snprintf(version,sizeof version,"v%s",ota_version);
        ui_text(584-text_width(version),365,version,ready?MINT:ICE);
    }
    struct footer_item keys[4]={{&t_b,&t_back}};
    int count=1;
    if(r->invalid)keys[count++]=(struct footer_item){&t_y,&t_hub_invalid};
    if(ready)keys[count++]=(struct footer_item){&t_x,&t_sd_update};
    keys[count++]=(struct footer_item){&t_a,indexed?&t_hub_view_games:&t_hub_retry};
    draw_footer(keys,count);
}
