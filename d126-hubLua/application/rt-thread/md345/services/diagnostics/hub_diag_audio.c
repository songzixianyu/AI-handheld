/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Independent speaker probes and single-use voice clips share one output. */
#include "services/diagnostics/hub_diag_audio.h"
#include "services/ai/hub_ai.h"
#include "drivers/audio/md_audio.h"
#include <rtthread.h>

enum {
    RATE=24000, FRAME=400, MIC_PERIOD=FRAME*2, SECONDS=5, CLIP=SECONDS*RATE,
    HISTORY=14, LEVEL_PERIODS=6, FLAT_SAMPLES=48000*600/1000,
    TONE_SAMPLES=RATE*400/1000
};
_Static_assert(CLIP%FRAME==0,"A recording must contain whole audio frames");
_Static_assert(TONE_SAMPLES%FRAME==0,"Tone must contain whole audio frames");
static struct diag_audio_status status;
static int16_t *clip;
static int16_t frame[HISTORY+MIC_PERIOD]; /* capture with history, or stereo output */
static unsigned used, length;
static struct {
    unsigned periods, constant;
    int low,high,previous;
} level;
static int center,scale;
static uint64_t start,last_io,drained;

static void discard(void)
{
    if(clip){
        rt_memset(clip,0,CLIP*sizeof *clip);
        rt_free(clip);
        clip=NULL;
    }
    used=length=0;
    center=scale=0;
    status.ready=false;
}

static void finish(int state,int error)
{
    if(status.state==DIAG_AUDIO_RECORDING)md_mic_stop();
    if(status.state==DIAG_AUDIO_PLAYING)md_audio_deinit();
    status.ready=state==DIAG_AUDIO_DONE && status.state==DIAG_AUDIO_RECORDING;
    if(!status.ready)discard();
    rt_memset(frame,0,sizeof frame);
    rt_memset(&level,0,sizeof level);
    status.state=state;
    status.error=error;
    status.progress=state==DIAG_AUDIO_DONE?100:0;
    if(state!=DIAG_AUDIO_DONE)status.peak=0;
}

void diag_audio_close(void)
{
    finish(DIAG_AUDIO_IDLE,0);
    status=(struct diag_audio_status){0};
}

static void begin(int mode,unsigned volume,int headphone,uint64_t now)
{
    bool tone=mode==DIAG_AUDIO_TONE1 || mode==DIAG_AUDIO_TONE2;
    if(mode==DIAG_AUDIO_MIC || tone)discard();
    if(tone)mode=mode==DIAG_AUDIO_TONE1?DIAG_AUDIO_SPK1:DIAG_AUDIO_SPK2;
    status=(struct diag_audio_status){.mode=mode,.tone=tone};
    if(ai_busy()){
        finish(DIAG_AUDIO_BUSY,-RT_EBUSY);
        return;
    }
    used=0;
    start=last_io=now;
    drained=0;
    if(mode==DIAG_AUDIO_MIC){
        clip=rt_malloc(CLIP*sizeof *clip);
        int rc=clip?md_mic_start():-RT_ENOMEM;
        if(rc)finish(DIAG_AUDIO_ERROR,rc);
        else status.state=DIAG_AUDIO_RECORDING;
    }else if(!tone && (!clip || !length)){
        finish(DIAG_AUDIO_ERROR,-RT_EEMPTY);
    }else if(!volume || headphone==1){
        finish(DIAG_AUDIO_MUTED,0);
    }else{
        if(tone)length=TONE_SAMPLES;
        int rc=md_audio_test_open(mode==DIAG_AUDIO_SPK1,mode==DIAG_AUDIO_SPK2);
        if(rc)finish(DIAG_AUDIO_ERROR,rc);
        else status.state=DIAG_AUDIO_PLAYING;
    }
}

/* 48 -> 24 kHz. Symmetric 15-tap half-band low-pass (Q15, Hamming).
 * Keep one extra bit of headroom until DC removal. Sum of absolute
 * coefficients is 42054, so the accumulator cannot overflow int32. */
static int16_t decimate(const int16_t *x)
{
    int sum=16384*x[7] + 9955*(x[6]+x[8]) - 2233*(x[4]+x[10])
           +528*(x[2]+x[12]) - 119*(x[0]+x[14]);
    return sum/65536;
}

static void complete_clip(void)
{
    /* A tap before the first frame or a short DC-only capture is unusable. */
    if(!used || level.constant==used*2){
        finish(DIAG_AUDIO_ERROR,-RT_EEMPTY);
        return;
    }
    length=used;
    int low=clip[0],high=clip[0];
    int64_t sum=0;
    for(unsigned i=0;i<length;i++){
        int sample=clip[i];
        sum+=sample;
        if(sample<low)low=sample;
        if(sample>high)high=sample;
    }
    center=(int)(sum/length);
    int peak=high-center>center-low?high-center:center-low;
    /* Both speakers get identical gain. Restore the headroom bit unless
     * the result would clip. Never normalize a weak mic or noise to full scale. */
    scale=peak<=15000?512:30000*256/peak;
    finish(DIAG_AUDIO_DONE,0);
}

static void record(uint64_t now,bool final)
{
    /* Stop the DMA producer on release, then consume only whole periods
     * already queued. Normal polls stay short even after a slow redraw. */
    if(final)md_mic_release();
    int16_t *input=frame+HISTORY;
    for(unsigned n=0;final || n<4;n++){
        int count=md_mic_read(input,MIC_PERIOD);
        if(!count){
            if(final)complete_clip();
            return;
        }
        if(count!=MIC_PERIOD){
            finish(DIAG_AUDIO_ERROR,-RT_EIO);
            return;
        }
        last_io=now;
        if(!level.periods)level.low=level.high=input[0];
        for(unsigned i=0;i<MIC_PERIOD;i++){
            int sample=input[i];
            if(sample<level.low)level.low=sample;
            if(sample>level.high)level.high=sample;
            if(sample!=level.previous)level.constant=0;
            level.previous=sample;
            if(++level.constant>=FLAT_SAMPLES){
                finish(DIAG_AUDIO_ERROR,-RT_EEMPTY);
                return;
            }
            if(i&1)clip[used++]=decimate(frame+i);
        }
        rt_memcpy(frame,frame+MIC_PERIOD,HISTORY*sizeof *frame);
        rt_memset(input,0,MIC_PERIOD*sizeof *input);
        if(++level.periods==LEVEL_PERIODS){
            status.peak=(unsigned)(level.high-level.low+1)/2;
            level.periods=0;
        }
        status.progress=used*100/CLIP;
        if(used==CLIP){
            complete_clip();
            return;
        }
    }
}

/* 96 steps per cycle at 24 kHz. Step by 2 for 500 Hz or 3 for 750 Hz.
 * Use a quarter sine and the same 10 ms fade as voice playback. */
static int tone_sample(unsigned pos)
{
    static const int16_t quarter[25]={
        0,523,1044,1561,2071,2572,3061,3538,4000,4445,4870,5275,5657,
        6015,6347,6652,6928,7175,7391,7575,7727,7846,7932,7983,8000
    };
    unsigned phase=pos*(status.mode==DIAG_AUDIO_SPK1?2u:3u)%96;
    unsigned i=phase%48;
    int sample=quarter[i>24?48-i:i];
    return phase>=48?-sample:sample;
}

static void play(uint64_t now,unsigned volume)
{
    md_audio_volume(volume);
    for(unsigned n=0;n<2 && used<length && md_audio_space();n++){
        for(unsigned i=0;i<FRAME;i++){
            unsigned pos=used+i;
            int sample=status.tone?tone_sample(pos):(clip[pos]-center)*scale/256;
            unsigned edge=pos<length/2?pos:length-1-pos;
            if(edge<RATE/100)sample=sample*(int)edge/(RATE/100);
            frame[i*2]=frame[i*2+1]=sample;
        }
        md_audio_submit(frame,FRAME);
        used+=FRAME;
        last_io=now;
        status.progress=used*99/length;
    }
    int queued=md_audio_test_pending();
    if(queued<0)finish(DIAG_AUDIO_ERROR,queued);
    else if(used==length && !queued){
        /* The DMA double buffer still holds up to 16.7 ms of audio. */
        if(!drained)drained=now;
        else if(now-drained>=20000)finish(DIAG_AUDIO_DONE,0);
    }
}

void diag_audio_poll(struct diag_audio_status *out,int mode,unsigned volume,uint64_t now)
{
    bool playing=status.state==DIAG_AUDIO_PLAYING;
    bool active=playing || status.state==DIAG_AUDIO_RECORDING;
    if(mode<0){
        finish(DIAG_AUDIO_IDLE,0);
        status.mode=0;
    }else if(playing && (!volume || out->headphone==1)){
        finish(DIAG_AUDIO_MUTED,0);
    }else if(active && (now-last_io>=250000 || (playing && now-start>=(SECONDS+2)*1000000u))){
        finish(DIAG_AUDIO_ERROR,-RT_ETIMEOUT);
    }else if(!active && ((mode>=DIAG_AUDIO_SPK1 && mode<=DIAG_AUDIO_MIC) ||
                         mode==DIAG_AUDIO_TONE1 || mode==DIAG_AUDIO_TONE2)){
        begin(mode,volume,out->headphone,now);
    }else if(status.state==DIAG_AUDIO_RECORDING){
        record(now,mode==DIAG_AUDIO_FINISH || now-start>=SECONDS*1000000u);
    }else if(playing){
        play(now,volume);
    }
    status.headphone=out->headphone;
    status.jack_raw=out->jack_raw;
    *out=status;
}
