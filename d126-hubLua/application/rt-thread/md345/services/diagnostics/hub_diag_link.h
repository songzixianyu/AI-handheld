/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum diag_result {
    DIAG_OFF=-3, DIAG_FAIL=-2, DIAG_MISSING=-1, DIAG_IDLE=0, DIAG_BUSY=1, DIAG_OK=2
};
enum { DIAG_AP_MAX=128 };
enum diag_ssid_kind { DIAG_SSID_TEXT, DIAG_SSID_HIDDEN, DIAG_SSID_INVALID };
struct diag_ap {
    char ssid[33]; /* Only valid printable UTF-8. Use a UI label for other kinds. */
    int8_t rssi;   /* dBm, or 0 if unavailable. */
    uint8_t kind;
};
struct diag_link {
    int tf,bt,wifi;
    unsigned tf_gb10,hci,ap_count; /* Decimal GB tenths. 1 GB = 1000000000 bytes. */
    bool truncated;
    struct diag_ap aps[DIAG_AP_MAX]; /* Strongest first, valid up to ap_count. */
};

/* UI thread only. Poll get() while visible, with a static destination. */
void diag_link_enter(void);
void diag_link_leave(void);
void diag_link_get(struct diag_link *out);
bool diag_link_sd_busy(void);
