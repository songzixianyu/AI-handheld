/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "services/store/store.h"

/* Only the UI thread runs an import. One item per tick, never auto-play. */
struct czl_status {
    enum { CZL_WORK, CZL_ASK, CZL_REPORT } phase;
    unsigned total, done, installed, failed;
    enum store_dl error;
    char file[68], problem[68]; /* 63-byte SDK id, extension and NUL */
    bool boot;
};
extern struct czl_status czl;
bool czl_begin(bool boot);
bool czl_step(bool confirm,bool skip);
