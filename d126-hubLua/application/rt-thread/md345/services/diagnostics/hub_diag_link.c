/* SPDX-License-Identifier: GPL-3.0-or-later */
/* D126 link checks adapted from diag345/diag_link.c (Apache-2.0).
 * No card writes, connection requests, pairing or traffic to a server. */
#include "services/diagnostics/hub_diag_link.h"
#include "services/network/hub_wifi.h"
#include "services/storage/md_library.h"
#include <rtthread.h>
#include <rtdevice.h>
#include <wlan_mgnt.h>
#include <stddef.h>
#include <string.h>

#if defined(CONFIG_AIC8800_BT_SUPPORT) && defined(AIC_USING_UART3) && \
    !defined(RT_USING_SERIAL_V2) && !defined(LPKG_NIMBLE_HCI_USING_RTT_UART)
#include <drivers/serial.h>
#define DIAG_HCI
#endif

static struct diag_link state;
static rt_thread_t volatile owner;
static volatile bool active,sd_busy;
static volatile unsigned generation;
static volatile bool scan_started;
static unsigned seen;
static rt_tick_t started;

static bool current(unsigned id)
{
    return active && id==generation;
}

bool diag_link_sd_busy(void)
{
    return sd_busy;
}

static int check_tf(unsigned *gb10)
{
    static unsigned char sector[512] __attribute__((aligned(64)));
    struct rt_device_blk_geometry geo={0};
    if(hub_usb_active())return DIAG_OFF;
    /* Do not queue a second hotplug event, change the mounted device's open
     * flags or disturb DFS. The normal library rescan handles new cards. */
    rt_device_t sd=rt_device_find("sd0");
    if(!sd)return DIAG_MISSING;
    if(sd->type!=RT_Device_Class_Block)return DIAG_FAIL;
    bool open_here=!sd->ref_count;
    if(open_here && rt_device_open(sd,RT_DEVICE_OFLAG_RDONLY)!=RT_EOK)return DIAG_FAIL;
    int result=DIAG_FAIL;
    if(rt_device_control(sd,RT_DEVICE_CTRL_BLK_GETGEOME,&geo)==RT_EOK &&
       geo.bytes_per_sector==sizeof sector && geo.sector_count>=2048 &&
       rt_device_read(sd,0,sector,1)==1){
        uint64_t bytes=(uint64_t)geo.sector_count*sizeof sector;
        /* Round once to the nearest tenth of a decimal GB. */
        *gb10=(unsigned)((bytes+50000000ULL)/100000000ULL);
        result=DIAG_OK;
    }
    memset(sector,0,sizeof sector);
    if(open_here)rt_device_close(sd);
    return result;
}

static int check_bt(unsigned id,unsigned *version)
{
#ifdef DIAG_HCI
    /* AIC8800DL Bluetooth firmware is initialized with the station driver.
     * HCI Read Local Version Information only. No reset, discovery or pairing. */
    if(!hub_wifi_enabled())return DIAG_OFF;
    if(rt_wlan_get_mode(RT_WLAN_DEVICE_STA_NAME)!=RT_WLAN_STATION)return DIAG_MISSING;
    rt_device_t uart=rt_device_find("uart3");
    struct serial_configure saved;
    if(!uart || uart->ref_count ||
       rt_device_control(uart,RT_SERIAL_GET_CONFIG,&saved)!=RT_EOK)return DIAG_FAIL;
    struct serial_configure cfg=saved;
    cfg.baud_rate=BAUD_RATE_1500000;
    cfg.data_bits=DATA_BITS_8;
    cfg.stop_bits=STOP_BITS_1;
    cfg.parity=PARITY_NONE;
    cfg.flowcontrol=RT_SERIAL_FLOWCONTROL_CTSRTS;
    cfg.function=RT_SERIAL_RS232_AUTO_FLOW_CTRL;
    if(rt_device_open(uart,RT_DEVICE_FLAG_INT_RX|RT_DEVICE_OFLAG_RDWR)!=RT_EOK)return DIAG_FAIL;
    int result=DIAG_FAIL;
    static const unsigned char request[]={1,1,16,0};
    unsigned char rx[64];
    if(rt_device_control(uart,RT_DEVICE_CTRL_CONFIG,&cfg)!=RT_EOK)goto done;
    rt_thread_mdelay(40);
    for(unsigned i=0;i<8 && rt_device_read(uart,0,rx,sizeof rx);i++){}
    if(!current(id) || rt_device_write(uart,0,request,sizeof request)!=sizeof request)goto done;
    rt_tick_t start=rt_tick_get();
    size_t len=0;
    result=DIAG_MISSING;
    while(current(id) && (rt_tick_t)(rt_tick_get()-start)<RT_TICK_PER_SECOND){
        size_t n=rt_device_read(uart,0,rx+len,sizeof rx-len);
        if(n>sizeof rx-len){result=DIAG_FAIL;break;}
        len+=n;
        for(size_t i=0;i+15<=len;i++){
            if(rx[i]==4 && rx[i+1]==14 && rx[i+2]==12 && rx[i+4]==1 && rx[i+5]==16){
                result=rx[i+6]?DIAG_FAIL:DIAG_OK;
                if(result==DIAG_OK)*version=rx[i+7];
                goto done;
            }
        }
        /* Keep partial H4 events, including those split across reads. */
        if(len>=15){
            memmove(rx,rx+len-14,14);
            len=14;
        }
        rt_thread_mdelay(5);
    }
done:
    if(rt_device_control(uart,RT_DEVICE_CTRL_CONFIG,&saved)!=RT_EOK)result=DIAG_FAIL;
    rt_device_close(uart);
    return result;
#else
    (void)id;
    (void)version;
    return DIAG_OFF;
#endif
}

/* SSIDs are length-prefixed bytes, not necessarily strings. Never pass partial
 * characters, embedded control codes or bidi overrides to the display. */
static unsigned ssid_kind(const uint8_t *name,unsigned n)
{
    bool blank=true;
    for(unsigned i=0;i<n;i++)
        if(name[i] && name[i]!=' '){blank=false;break;}
    if(blank)return DIAG_SSID_HIDDEN;
    for(unsigned i=0;i<n;){
        uint32_t cp=name[i++];
        if(cp>=0x80){
            if(cp<0xc2 || cp>0xf4)return DIAG_SSID_INVALID;
            unsigned count=cp<0xe0?1:cp<0xf0?2:3;
            if(n-i<count)return DIAG_SSID_INVALID;
            cp&=0x7f>>(count+1);
            for(unsigned j=0;j<count;j++){
                uint8_t b=name[i++];
                if((b&0xc0)!=0x80)return DIAG_SSID_INVALID;
                cp=(cp<<6)|(b&0x3f);
            }
            if((count==2 && cp<0x800) || (count==3 && cp<0x10000) ||
               (cp>=0xd800 && cp<=0xdfff) || cp>0x10ffff)return DIAG_SSID_INVALID;
        }
        if(cp<32 || (cp>=0x7f && cp<=0x9f) || cp==0x061c || cp==0xfeff ||
           (cp>=0x200b && cp<=0x200f) || (cp>=0x2028 && cp<=0x202e) ||
           (cp>=0x2060 && cp<=0x206f))return DIAG_SSID_INVALID;
    }
    return DIAG_SSID_TEXT;
}

static int strength(int dbm)
{
    return dbm?dbm:-128;
}

/* Merge repeat announcements and multiple radios using the same display name.
 * Hidden and undecodable names each get one placeholder. At capacity keep the
 * strongest names even if the driver delivered weaker ones first. */
static void scan_report(const struct rt_wlan_info *info)
{
    struct diag_ap ap={0};
    unsigned n=info->ssid.len;
    if(n>=sizeof ap.ssid || n>sizeof info->ssid.val)ap.kind=DIAG_SSID_INVALID;
    else{
        ap.kind=ssid_kind(info->ssid.val,n);
        if(ap.kind==DIAG_SSID_TEXT)memcpy(ap.ssid,info->ssid.val,n);
    }
    if(info->rssi<0 && info->rssi>=-127)ap.rssi=info->rssi;
    rt_enter_critical();
    if(active && scan_started && state.wifi==DIAG_BUSY){
        unsigned i,weakest=0;
        for(i=0;i<seen;i++){
            struct diag_ap *a=&state.aps[i];
            if(a->kind==ap.kind && !strcmp(a->ssid,ap.ssid))break;
            if(strength(a->rssi)<strength(state.aps[weakest].rssi))weakest=i;
        }
        if(i==DIAG_AP_MAX){
            state.truncated=true;
            i=weakest;
        }
        if(i==seen || strength(ap.rssi)>strength(state.aps[i].rssi)){
            state.aps[i]=ap;
            if(i==seen)seen++;
        }
    }
    rt_exit_critical();
}

/* The UI owns scan start/stop. After unregistering the callback the WLAN
 * worker publishes its terminal state. Sort once, outside the critical section. */
static void poll_scan(void)
{
    if(!active || state.wifi!=DIAG_BUSY)return;
    struct transfer t;
    bool busy=transfer_snapshot(&t);
    bool expired=(rt_tick_t)(rt_tick_get()-started)>=20u*RT_TICK_PER_SECOND;
    if(!scan_started && !busy && !expired && hub_wifi_enabled()){
        scan_started=true;
        if(hub_wifi_probe(scan_report))return;
        scan_started=false;
    }
    int result=DIAG_FAIL;
    if(!hub_wifi_enabled())result=DIAG_OFF;
    else if(scan_started && !busy)result=t.state==U_SCANNED?DIAG_OK:DIAG_FAIL;
    else if(!expired)return;
    if(scan_started && busy)transfer_stop();
    rt_enter_critical();
    scan_started=false;
    rt_exit_critical();
    if(result==DIAG_OK){
        for(unsigned i=1;i<seen;i++){
            struct diag_ap ap=state.aps[i];
            unsigned j=i;
            while(j && strength(state.aps[j-1].rssi)<strength(ap.rssi)){
                state.aps[j]=state.aps[j-1];
                j--;
            }
            state.aps[j]=ap;
        }
        state.ap_count=seen;
    }else{
        state.truncated=false;
        memset(state.aps,0,sizeof state.aps);
    }
    rt_enter_critical();
    state.wifi=result;
    rt_exit_critical();
}

/* A quick re-entry reuses a draining worker. Never publish old card/HCI
 * results to a new page or let USB take the card while its read is pending. */
static void link_worker(void *unused)
{
    (void)unused;
    for(;;){
        rt_enter_critical();
        if(!active || (state.tf!=DIAG_BUSY && state.bt!=DIAG_BUSY)){
            owner=NULL;
            rt_exit_critical();
            return;
        }
        unsigned id=generation;
        bool check=state.tf==DIAG_BUSY;
        bool waiting=state.wifi==DIAG_BUSY;
        sd_busy=check;
        rt_exit_critical();
        if(check){
            unsigned gb10=0;
            int tf=check_tf(&gb10);
            rt_enter_critical();
            sd_busy=false;
            if(current(id)){
                state.tf=tf;
                state.tf_gb10=gb10;
            }
            rt_exit_critical();
            continue;
        }
        /* On a fresh board the Wi-Fi worker first initializes the combo chip. */
        if(waiting){rt_thread_mdelay(50);continue;}
        if(!current(id))continue;
        unsigned hci=0;
        int bt=check_bt(id,&hci);
        rt_enter_critical();
        if(current(id)){
            state.bt=bt;
            state.hci=hci;
        }
        rt_exit_critical();
    }
}

void diag_link_enter(void)
{
    if(active)diag_link_leave();
    started=rt_tick_get();
    seen=0;
    rt_enter_critical();
    generation++;
    active=true;
    state.tf=state.bt=DIAG_BUSY;
    state.wifi=hub_wifi_enabled()?DIAG_BUSY:DIAG_OFF;
    rt_exit_critical();
    poll_scan();
    /* The old worker, if any, now belongs to this generation. */
    if(owner)return;
    owner=rt_thread_create("d-link",link_worker,NULL,6144,21,10);
    if(owner){
        if(rt_thread_startup(owner)==RT_EOK)return;
        rt_thread_delete(owner);
        owner=NULL;
    }
    state.tf=state.bt=DIAG_FAIL;
}

void diag_link_get(struct diag_link *out)
{
    poll_scan();
    /* The AP list is immutable after publication. Only the small header can
     * change concurrently while the device worker completes its checks. */
    rt_enter_critical();
    memcpy(out,&state,offsetof(struct diag_link,aps));
    rt_exit_critical();
    if(out->ap_count)memcpy(out->aps,state.aps,out->ap_count*sizeof out->aps[0]);
}

void diag_link_leave(void)
{
    rt_enter_critical();
    active=false;
    generation++;
    bool stop=scan_started;
    scan_started=false;
    rt_exit_critical();
    struct transfer t;
    if(stop && transfer_snapshot(&t))transfer_stop();
    memset(&state,0,sizeof state);
}
