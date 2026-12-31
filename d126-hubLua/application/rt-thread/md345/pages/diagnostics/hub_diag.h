/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "drivers/input/md_keys.h"
#include "services/diagnostics/hub_diag_audio.h"
#include "services/diagnostics/hub_diag_board.h"
#include "services/diagnostics/hub_diag_link.h"

enum { DIAG_HOLD_MS=200, DIAG_EXIT_MS=800, DIAG_WIFI_ROWS=6, DIAG_PERIOD_US=3000000 };
struct hub_diag_state {
    struct md_key_sources keys;
    uint32_t blocked, armed, released, travel[2], held;
    unsigned hold_ms, ap_start;
    bool playing; /* Either half of the shared codec is running. */
    uint64_t hold, next, next_pulse, next_light, next_link, next_list;
    uint64_t next_tone, second_tone;
    int mv, target, result[DIAG_AUDIO_MIC+1];
    struct hub_diag_board board;
    struct diag_audio_status audio;
    struct diag_link link;
};
extern struct hub_diag_state diag_ui;
void hub_diag_enter(void);
void hub_diag_leave(void);
/* True only when the operator holds B alone to return to the menu. */
bool hub_diag_tick(unsigned volume,bool *redraw);
