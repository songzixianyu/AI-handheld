/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pages/diagnostics/hub_diag.h"
#include "drivers/power/hub_monitor.h"
#include <aic_core.h>
#include <aic_time.h>
#include <string.h>

struct hub_diag_state diag_ui;

void hub_diag_leave(void)
{
    diag_audio_close();
    hub_diag_board_leave();
    diag_link_leave();
    /* Nearby SSIDs are for this screen only. */
    memset(&diag_ui,0,sizeof diag_ui);
}

void hub_diag_enter(void)
{
    struct hub_diag_state *s=&diag_ui;
    memset(s,0,sizeof *s);
    s->mv=-1;
    md_keys_sources(&s->keys);
    s->blocked=s->keys.gpio;
    hub_diag_board_enter();
    diag_link_enter();
    bool first=false;
    hub_diag_tick(0,&first);
}

/* Use physical edges only. A held on entry, stick directions and repeat
 * events must never count as switches pressed by the operator. */
static bool controls(struct hub_diag_state *s,uint64_t now,bool *redraw)
{
    uint32_t old=s->keys.gpio;
    md_keys_sources(&s->keys);
    uint32_t down=s->keys.gpio;
    s->blocked&=down;
    s->released|=s->armed & ~down;
    s->armed=(s->armed & down) | (down & ~old & ~s->blocked);
    for(unsigned i=0;i<2;i++)s->travel[i]|=s->keys.stick[i].directions;
    if(old!=down)*redraw=true;
    /* A held through menu entry, auto-repeat and chords do not arm a
     * recording. After one trigger the user must release and press again. */
    if(!old && !s->blocked && (down==MD_KEY_B || down==MD_KEY_X || down==MD_KEY_A)){
        s->held=down;
        s->hold=now;
    }
    s->hold_ms=0;
    if(s->held==MD_KEY_B && (down==MD_KEY_B || !down)){
        s->hold_ms=(unsigned)((now-s->hold)/1000);
        if(s->hold_ms>=DIAG_EXIT_MS)return true;
    }
    if(s->held!=down){
        s->held=0;
        s->hold_ms=0;
    }
    return false;
}

static void poll_codec(struct hub_diag_state *s,int mode,unsigned volume,uint64_t now,bool *redraw)
{
    struct diag_audio_status *a=&s->audio;
    int state=a->state;
    a->headphone=s->board.headphone;
    a->jack_raw=s->board.jack_raw;
    diag_audio_poll(a,mode,volume>30?30:volume,now);
    /* Keep the manual voice and microphone results across periodic tones. */
    if(!a->tone)s->result[a->mode]=a->state;
    s->playing=a->state==DIAG_AUDIO_RECORDING || a->state==DIAG_AUDIO_PLAYING;
    if(a->state!=state || mode)*redraw=true;
}

static bool preparing(const struct hub_diag_state *s)
{
    return s->held==MD_KEY_X || s->held==MD_KEY_A;
}

static void defer_tones(struct hub_diag_state *s,uint64_t now)
{
    /* Allow the jack to settle on entry. Never catch up after a voice test. */
    s->next_tone=now+500000;
    s->second_tone=0;
}

static void auto_sound(struct hub_diag_state *s,unsigned volume,uint64_t now,bool *redraw)
{
    if(s->held || s->board.motor_on)return;
    if(now>=s->next_tone){
        /* Schedule both even if amplifier 1 fails to open. */
        s->next_tone=now+DIAG_PERIOD_US;
        s->second_tone=now+750000;
        poll_codec(s,DIAG_AUDIO_TONE1,volume,now,redraw);
    }else if(s->second_tone && now>=s->second_tone){
        s->second_tone=0;
        poll_codec(s,DIAG_AUDIO_TONE2,volume,now,redraw);
    }
}

static void sound(struct hub_diag_state *s,unsigned volume,uint64_t now,bool *redraw)
{
    if(!volume || s->board.headphone==1){
        /* No deferred replay after unplugging or restoring volume. */
        defer_tones(s,now);
        if(s->playing){
            if(!s->audio.tone){
                s->result[s->target]=DIAG_AUDIO_MUTED;
                s->result[DIAG_AUDIO_MIC]=DIAG_AUDIO_IDLE;
            }
            diag_audio_close();
            s->audio=(struct diag_audio_status){0};
            s->playing=false;
            *redraw=true;
        }
        if(preparing(s))s->held=0;
        return;
    }

    if(preparing(s) && now-s->hold>=DIAG_HOLD_MS*1000u && !s->board.motor_on){
        /* A new deliberate hold can cut short the previous replay. */
        if(s->playing)diag_audio_close();
        if(!s->audio.tone && s->audio.state==DIAG_AUDIO_PLAYING)s->result[s->target]=DIAG_AUDIO_IDLE;
        defer_tones(s,now);
        s->target=s->held==MD_KEY_X?DIAG_AUDIO_SPK1:DIAG_AUDIO_SPK2;
        s->held=0;
        s->result[s->target]=DIAG_AUDIO_IDLE;
        poll_codec(s,DIAG_AUDIO_MIC,volume,now,redraw);
        return;
    }
    if(!s->playing){
        auto_sound(s,volume,now,redraw);
        return;
    }
    if(s->audio.state==DIAG_AUDIO_RECORDING){
        uint32_t key=s->target==DIAG_AUDIO_SPK1?MD_KEY_X:MD_KEY_A;
        /* The owner stays latched even if another switch is tested. */
        poll_codec(s,(s->keys.gpio&key)?0:DIAG_AUDIO_FINISH,volume,now,redraw);
        if(s->audio.state==DIAG_AUDIO_DONE && s->audio.ready)
            poll_codec(s,s->target,volume,now,redraw);
    }else poll_codec(s,0,volume,now,redraw);
    if(!s->playing && !s->audio.tone)defer_tones(s,now);
}

bool hub_diag_tick(unsigned volume,bool *redraw)
{
    struct hub_diag_state *s=&diag_ui;
    uint64_t now=aic_get_time_us();
    if(controls(s,now,redraw))return true;
    /* Keep the light on its regular schedule. Defer a motor pulse that
     * overlaps a recording and never replay a backlog of missed pulses. */
    if(now>=s->next_light){
        hub_diag_board_light();
        s->next_light=now+DIAG_PERIOD_US;
        *redraw=true;
    }
    s->board=*hub_diag_board_poll();
    sound(s,volume,now,redraw);
    if(now>=s->next_pulse && !preparing(s) && s->audio.state!=DIAG_AUDIO_RECORDING){
        hub_diag_board_pulse();
        s->next_pulse=now+DIAG_PERIOD_US;
        *redraw=true;
    }
    if(now>=s->next_link){
        s->next_link=now+250000;
        diag_link_get(&s->link);
        s->mv=hub_battery_mv();
        if(s->ap_start>=s->link.ap_count || s->link.ap_count<=DIAG_WIFI_ROWS){
            s->ap_start=0;
            s->next_list=0;
        }else if(!s->next_list)s->next_list=now+DIAG_PERIOD_US;
        else if(now>=s->next_list){
            s->ap_start+=DIAG_WIFI_ROWS;
            if(s->ap_start>=s->link.ap_count)s->ap_start=0;
            s->next_list=now+DIAG_PERIOD_US;
        }
    }
    if(now>=s->next){
        s->next=now+50000;
        *redraw=true;
    }
    return false;
}
