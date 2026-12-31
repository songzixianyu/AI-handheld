/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Single-pass 640 x 480 factory view. Inputs never change pages. */
#define DIAG_TILE RGB(0x172e31)
#define DIAG_EDGE RGB(0x395b59)
#define DIAG_AQUA RGB(0x9ee6f7)
#define DIAG_WARN RGB(0xffb08c)

static void diag_tile(int x,int y,int w,int h)
{
    box(x,y,w,h,13,DIAG_TILE);
}

static int diag_width(const char *p,int size)
{
    if(size==18)return text_width(p);
    int width=0;
    while(*p)width+=hub_cell_width(hub_next_char(&p))*size/18;
    return width;
}

static void diag_text(int x,int cy,int size,uint16_t color,const char *s,int align)
{
    if(align)x-=diag_width(s,size)/(align==1?2:1);
    ui_label(x,cy,s,color,size,WIDTH-x);
}

#include "pages/diagnostics/hub_diag_controls.inc"

static void diag_header(void)
{
    hub_title_end=64;
    for(int y=0;y<480;y++)strip(0,y,640,mix(RGB(0x143330),RGB(0x0a191f),y/15));
    for(int i=0;i<3;i++)box(19+i*10,13+(i==1?5:0),7,21,3,i==1?HONEY:MINT);
    diag_text(58,24,hub_english()?20:24,ICE,tr("硬件自检","Self-test"),0);
    unsigned tested=0;
    for(unsigned i=0;i<18;i++)tested+=(diag_ui.released>>i)&1u;
    char line[24];
    snprintf(line,sizeof line,tr("按键  %u / 18","Keys  %u / 18"),tested);
    diag_text(200,25,18,tested==18?MINT:ICE,line,0);
    for(unsigned i=0;i<18;i++)box(337+i*7,19,5,12,2,i<tested?MINT:DIAG_EDGE);
    key(488,24,&t_b,DIM);
    diag_text(528,24,18,DIM,tr("长按退出","Hold: exit"),0);
    if(diag_ui.hold_ms)box(488,40,1+130*diag_ui.hold_ms/DIAG_EXIT_MS,3,0,MINT);
}

static const char *diag_result_text(int state)
{
    switch(state){
    case DIAG_MISSING:return tr("未检测到","Missing");
    case DIAG_OFF:return tr("未启用","Off");
    case DIAG_FAIL:return tr("失败","Failed");
    case DIAG_BUSY:return tr("检测中","Busy");
    default:return "--";
    }
}

static const char *diag_speaker(int state)
{
    switch(state){
    case DIAG_AUDIO_RECORDING:return tr("录音中","Rec");
    case DIAG_AUDIO_PLAYING:return tr("播放中","Playing");
    case DIAG_AUDIO_DONE:return tr("已播放","Played");
    case DIAG_AUDIO_BUSY:return tr("占用","Busy");
    case DIAG_AUDIO_ERROR:return tr("失败","Failed");
    case DIAG_AUDIO_MUTED:return tr("静音","Muted");
    default:return "--";
    }
}

/* Approximate log scale with integer steps, so quiet speech remains visible.
 * The color denotes activity only. No uncalibrated pass threshold. */
static unsigned diag_level_width(unsigned level)
{
    if(!level)return 0;
    unsigned base=1,octave=0;
    while(base*2<=level && octave<15){base*=2;octave++;}
    return octave>=15?135:1+octave*9+(level-base)*9/base;
}

static void diag_status_view(const struct md_ui *ui)
{
    const struct hub_diag_state *s=&diag_ui;
    const struct hub_diag_board *b=&s->board;
    const struct diag_link *l=&s->link;
    char line[64];
    diag_tile(16,240,325,201);
    if(ui->meter.pct>=0)snprintf(line,sizeof line,"%d%%",ui->meter.pct);
    else snprintf(line,sizeof line,"--%%");
    diag_text(29,257,18,ui->meter.pct>=0?MINT:HONEY,line,0);
    snprintf(line,sizeof line,"%d mV",s->mv);
    diag_text(86,257,16,s->mv>0?ICE:HONEY,s->mv>0?line:"-- mV",0);
    snprintf(line,sizeof line,"USB %d  STAT %d",!!b->usb,!!b->stat);
    diag_text(328,257,16,DIM,line,2);
    if(l->tf!=DIAG_OK)snprintf(line,sizeof line,"TF %s",diag_result_text(l->tf));
    else if(!l->tf_gb10)snprintf(line,sizeof line,"TF <0.1 GB");
    else snprintf(line,sizeof line,"TF %u.%u GB",l->tf_gb10/10,l->tf_gb10%10);
    diag_text(29,284,16,l->tf==DIAG_OK?MINT:HONEY,line,0);
    if(l->bt==DIAG_OK)snprintf(line,sizeof line,"BT HCI 0x%02X",l->hci);
    else snprintf(line,sizeof line,"BT %s",diag_result_text(l->bt));
    diag_text(328,284,16,l->bt==DIAG_OK?MINT:HONEY,line,2);
    const int axis[]={b->x,b->y,b->z};
    for(int i=0;i<3;i++){
        int x=29+103*i;
        diag_text(x,311,16,DIM,i==0?"X":i==1?"Y":"Z",0);
        snprintf(line,sizeof line,"%d",axis[i]);
        diag_text(x+81,311,16,b->accel_ok?ICE:HONEY,b->accel_ok?line:"--",2);
    }
    strip(29,325,299,DIAG_EDGE);
    int mic=s->result[DIAG_AUDIO_MIC];
    bool live=mic==DIAG_AUDIO_RECORDING;
    diag_text(29,338,16,DIM,tr("麦克风","Mic"),0);
    snprintf(line,sizeof line,"%u",s->audio.peak);
    diag_text(164,338,16,live?ICE:HONEY,
              mic==DIAG_AUDIO_ERROR?tr("异常","Error"):mic==DIAG_AUDIO_BUSY?tr("占用","Busy"):
              live?line:mic==DIAG_AUDIO_DONE?tr("已收音","Done"):tr("待录音","Idle"),2);
    box(29,351,135,6,3,DIAG_EDGE);
    unsigned level=live?diag_level_width(s->audio.peak):0;
    if(level)box(29,351,level,6,level>6?3:0,DIAG_AQUA);
    diag_text(181,342,16,DIM,tr("耳机","Jack"),0);
    snprintf(line,sizeof line,"%s %d",b->headphone<0?"?":b->headphone?"IN":"OUT",b->jack_raw);
    diag_text(328,342,16,b->headphone==0?ICE:HONEY,b->jack_raw<0?"--":line,2);
    for(int i=0;i<2;i++){
        int channel=i?DIAG_AUDIO_SPK2:DIAG_AUDIO_SPK1;
        int state=live && s->target==channel?DIAG_AUDIO_RECORDING:s->result[channel];
        bool tone=s->audio.tone && s->audio.mode==channel && s->audio.state!=DIAG_AUDIO_DONE;
        if(tone)state=s->audio.state;
        bool active=state==DIAG_AUDIO_PLAYING || state==DIAG_AUDIO_RECORDING;
        if(active)box(i?174:22,359,i?161:142,26,7,live?HONEY:MINT);
        diag_text(i?181:29,372,16,active?INK:DIM,i?tr("喇叭 2","SPK2"):tr("喇叭 1","SPK1"),0);
        uint16_t color=active?INK:state==DIAG_AUDIO_DONE?DIAG_AQUA:state==DIAG_AUDIO_IDLE?DIM:HONEY;
        diag_text(i?328:156,372,16,color,tone && active?tr("试音","Tone"):diag_speaker(state),2);
    }
    strip(29,388,299,DIAG_EDGE);
    diag_disk(34,414,5,b->motor_on?HONEY:b->pulses?MINT:DIAG_WARN);
    diag_text(47,414,16,ICE,tr("短振","Motor"),0);
    snprintf(line,sizeof line,"%u",b->pulses);
    diag_text(135,414,16,b->pulses?MINT:HONEY,line,2);
    diag_disk(162,414,5,b->led_on?ICE:b->lights?MINT:DIAG_WARN);
    diag_text(175,414,16,ICE,tr("灯","LED"),0);
    snprintf(line,sizeof line,"%u",b->lights);
    diag_text(256,414,16,b->lights?MINT:HONEY,line,2);
    diag_text(328,414,16,DIM,"/ 3 s",2);
}

/* Retain identifying suffixes (line number, band) without splitting UTF-8. */
static void diag_network_name(const char *name,int y)
{
    if(text_width(name)<=162){
        ui_label(362,y,name,ICE,18,162);
        return;
    }
    const char *tail=name;
    while(*tail && text_width(tail)>54)hub_next_char(&tail);
    int end=524-text_width(tail);
    int dots=text_width("...");
    int used=ui_label(362,y,name,ICE,18,end-362-dots);
    ui_label(362+used,y,"...",DIM,18,dots);
    ui_label(362+used+dots,y,tail,ICE,18,162-used-dots);
}

static void diag_wifi_view(void)
{
    const struct diag_link *l=&diag_ui.link;
    char line[40];
    diag_tile(349,240,275,201);
    diag_text(362,258,18,ICE,tr("附近 Wi-Fi","Wi-Fi"),0);
    unsigned start=diag_ui.ap_start, stop=start+DIAG_WIFI_ROWS;
    if(stop>l->ap_count)stop=l->ap_count;
    if(l->wifi==DIAG_OK && stop){
        snprintf(line,sizeof line,"%u-%u / %u%s",start+1,stop,l->ap_count,l->truncated?"+":"");
        diag_text(611,258,16,DIM,line,2);
    }
    strip(362,275,249,DIAG_EDGE);
    if(l->wifi!=DIAG_OK || !stop){
        diag_text(486,348,18,HONEY,l->wifi==DIAG_OK?tr("未发现热点","No networks"):
                  l->wifi==DIAG_BUSY?tr("扫描中","Scanning"):diag_result_text(l->wifi),1);
        return;
    }
    for(unsigned i=start;i<stop;i++){
        int y=290+(i-start)*26;
        const struct diag_ap *ap=&l->aps[i];
        const char *ssid=ap->kind==DIAG_SSID_HIDDEN?tr("隐藏网络","Hidden"):
                         ap->kind==DIAG_SSID_INVALID?tr("非 UTF-8","Non-UTF8"):ap->ssid;
        /* Keep a fixed signal column even for 32-byte or wide SSIDs. */
        diag_network_name(ssid,y);
        if(ap->rssi)snprintf(line,sizeof line,"%d dBm",ap->rssi);
        else snprintf(line,sizeof line,"-- dBm");
        diag_text(611,y,16,ap->rssi?DIAG_AQUA:HONEY,line,2);
    }
}

static void diag_audio_hint(const struct md_ui *ui)
{
    const struct hub_diag_state *s=&diag_ui;
    if(s->board.headphone==1 || !ui->volume){
        diag_text(320,460,18,HONEY,s->board.headphone==1?
            tr("请拔出耳机后再测试喇叭","Unplug headphones to test speakers"):
            tr("当前静音，请退出自检调高音量","Muted. Exit and raise volume"),1);
        return;
    }
    if(s->audio.state==DIAG_AUDIO_RECORDING){
        diag_disk(30,460,6,DIAG_WARN);
        diag_text(46,460,18,ICE,tr("请说话，松开回放","Release to play"),0);
        box(246,456,252,8,4,DIAG_EDGE);
        unsigned w=s->audio.progress*252/100;
        if(w)box(246,456,w,8,w>8?4:0,MINT);
        char line[24];
        unsigned tenths=s->audio.progress/2;
        snprintf(line,sizeof line,"%u.%u / 5 s",tenths/10,tenths%10);
        diag_text(615,460,18,ICE,line,2);
        return;
    }
    const char *hint=tr("长按录音，松开回放，最长 5 秒","Hold to record (max 5 s)");
    uint16_t color=DIM;
    if(s->result[DIAG_AUDIO_MIC]==DIAG_AUDIO_ERROR || s->result[DIAG_AUDIO_MIC]==DIAG_AUDIO_BUSY){
        hint=tr("录音失败，松开后重试","Release and retry recording");
        color=HONEY;
    }else if(s->audio.state==DIAG_AUDIO_PLAYING && !s->audio.tone){
        hint=s->target==DIAG_AUDIO_SPK1?tr("喇叭 1 正在回放","Playing speaker 1"):
                                        tr("喇叭 2 正在回放","Playing speaker 2");
        color=MINT;
    }
    key(31,460,&t_x,HONEY);
    diag_text(71,460,18,ICE,tr("喇叭 1","SPK1"),0);
    diag_text(320,460,18,color,hint,1);
    key(510,460,&t_a,MINT);
    diag_text(550,460,18,ICE,tr("喇叭 2","SPK2"),0);
}

static void diag_test_view(const struct md_ui *ui)
{
    diag_header();
    diag_controls_view();
    diag_status_view(ui);
    diag_wifi_view();
    diag_audio_hint(ui);
}
