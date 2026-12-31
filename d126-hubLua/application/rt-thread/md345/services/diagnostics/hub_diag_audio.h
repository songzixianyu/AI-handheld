/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum diag_audio_mode {
    DIAG_AUDIO_SPK1=1, DIAG_AUDIO_SPK2, DIAG_AUDIO_MIC, DIAG_AUDIO_FINISH,
    DIAG_AUDIO_TONE1, DIAG_AUDIO_TONE2
};
enum diag_audio_state {
    DIAG_AUDIO_IDLE, DIAG_AUDIO_PLAYING, DIAG_AUDIO_RECORDING,
    DIAG_AUDIO_DONE=4, DIAG_AUDIO_ERROR,
    DIAG_AUDIO_BUSY, DIAG_AUDIO_MUTED
};
struct diag_audio_status {
    int mode, state;
    int headphone, jack_raw; /* PA7 status: 1 inserted, 0 unplugged, -1 unknown. */
    unsigned peak, progress; /* MIC: latest 100 ms half-range. Progress: 0..100. */
    int error; /* Negative RT-Thread code for errors or busy, otherwise 0. */
    bool ready; /* Recording completed. Dispatch one SPK1/2 command. */
    bool tone;  /* Standalone speaker probe. mode is the physical SPK1/2. */
};

/* Start with MIC, poll with 0, send FINISH on release. After at most 5 s,
 * a successful recording reports MIC + DONE + ready. SPK1/2 consumes it.
 * TONE1/2 generates a local test signal without capture or clip allocation.
 * -1 cancels and clears. Always call close on exit. */
void diag_audio_poll(struct diag_audio_status *out,int mode,unsigned volume,uint64_t now_us);
void diag_audio_close(void);
