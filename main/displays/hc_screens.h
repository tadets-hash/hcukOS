// hcukOS beta4 - branded LCD screens (320x170) after the original v1 mockups, in the current
// HashChaserUK colours (navy, orange, gold): home (total hashrate + logo tile + split of every
// pool), pools, temperatures, best shares and an uploaded-image (splash) screen.
// Built lazily by the LVGL task once WiFi, the web server and mining are up (see hc_lcd.h);
// all objects live in the LVGL heap (PSRAM), update() only sets label texts / sizes.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include "lvgl.h"
#include "../hashchaser/hc_service.h"
#include "../hashchaser/hc_beta5.h"
#include "../stratum/stratum_limits.h"

LV_FONT_DECLARE(hc_font_orb36);
LV_FONT_DECLARE(hc_font_orb20);
LV_FONT_DECLARE(hc_font_raj16);
LV_FONT_DECLARE(hc_font_raj13);
LV_IMG_DECLARE(hc_img_logo);

struct HcLcdPool {
    int pool;         // 1..6
    int status;       // hc::PoolStatus
    int effPermille;  // effective share after redistribution
    bool onBackup;
    float gh;
    char name[24];
};

struct HcLcdData {
    float hashGh = 0;
    float asicT = 0, vrT = 0;
    int fanPct = 0, fanRpm = 0;
    float powerW = 0;
    int freq = 0, mv = 0;
    char ip[20] = "";
    char sched[24] = "";
    char clock[16] = "";     // UK local time "22:14" ("" = not synced)
    bool hcActive = false;   // multi-pool manager running
    bool safeMode = false;
    int nPools = 0;          // pools in use (HC: every enabled pool, stock: 1 or 2)
    HcLcdPool pools[STRATUM_MAX_CONN];
    uint64_t accepted = 0, rejected = 0;
    char bestSession[16] = "";
    char uptime[20] = "";
    hc::BestLcd best{};
    char bestPoolName[5][16] = {};
};

class HcScreens {
  public:
    lv_obj_t *home = nullptr;
    lv_obj_t *pools = nullptr;
    lv_obj_t *temps = nullptr;
    lv_obj_t *best = nullptr;
    lv_obj_t *splash = nullptr;

    // returns false when an object could not be created (caller falls back to the stock screens)
    bool init();
    void update(const HcLcdData &d);           // LVGL mutex held
    void setDefaultLogo(const lv_img_dsc_t *custom); // beta6: user home logo (nullptr = HashChaserUK)
    void setLogo(const lv_img_dsc_t *thumb);   // nullptr = HashChaserUK brand logo
    void setSplash(const lv_img_dsc_t *img);   // image shown on the splash screen
    // beta5: POSSIBLE BLOCK! / NEW BEST alert on the top layer (above every screen); LVGL mutex held
    bool showAlert(const hc::AlertLcd &a, const char *headerRight);
    void hideAlert();
    bool alertShown() const { return m_alert != nullptr; }

  private:
    static const int NSCR = 4;
    lv_obj_t *m_hdrRight[NSCR] = {};
    // home
    lv_obj_t *m_hash = nullptr, *m_hashUnit = nullptr, *m_homeSub = nullptr, *m_splitTxt = nullptr;
    lv_obj_t *m_logo = nullptr;
    const lv_img_dsc_t *m_logoSrc = nullptr;
    const lv_img_dsc_t *m_defLogo = nullptr;
    lv_obj_t *m_splitBar = nullptr;
    lv_obj_t *m_seg[STRATUM_MAX_CONN] = {}, *m_segLbl[STRATUM_MAX_CONN] = {};
    lv_obj_t *m_chip[4] = {};
    // pools
    lv_obj_t *m_schedBar = nullptr;
    lv_obj_t *m_row[STRATUM_MAX_CONN] = {};
    lv_obj_t *m_rowNr[STRATUM_MAX_CONN] = {}, *m_rowPct[STRATUM_MAX_CONN] = {}, *m_rowName[STRATUM_MAX_CONN] = {},
             *m_rowGh[STRATUM_MAX_CONN] = {}, *m_rowSt[STRATUM_MAX_CONN] = {}, *m_rowDot[STRATUM_MAX_CONN] = {};
    lv_obj_t *m_noPools = nullptr;
    // temps
    lv_obj_t *m_asic = nullptr, *m_vr = nullptr, *m_asicBar = nullptr, *m_vrBar = nullptr;
    lv_obj_t *m_cell[4] = {};
    lv_obj_t *m_effLine = nullptr, *m_infoLine = nullptr;
    // best
    lv_obj_t *m_bVal[5] = {}, *m_bDate[5] = {}, *m_bPool[5] = {};
    // splash
    lv_obj_t *m_splashImg = nullptr;
    // beta5 alert overlay (created on demand, deleted on dismiss)
    lv_obj_t *m_alert = nullptr;

    lv_obj_t *screen(int idx, const char *title);
};

// pure helper (host tested): "162.4" + "T" style split of a difficulty for the big LCD digits
void hcDiffParts(double d, char *num, size_t numLen, char *unit, size_t unitLen);

// pure helper (host tested): split-bar segment widths for every pool in use. Every pool gets a
// minimum width so it is always labelled, the rest is shared by the effective percentages.
int hcSplitWidths(const int *effPermille, int n, int total, int *out);
