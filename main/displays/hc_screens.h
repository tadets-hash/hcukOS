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
#include "../hashchaser/hc_v2fw.h"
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
    // v2.0.0-alpha.2: one row per distinct coin that is being mined (LCD price screen)
    hc::V2Coin coins[hc::V2_COINS_MAX]{};
    int nCoins = 0;
    char bestAll[16] = "";  // all-time best (NVS), the "BD" chip on the home screen
};

class HcScreens {
  public:
    lv_obj_t *home = nullptr;
    lv_obj_t *pools = nullptr;
    lv_obj_t *temps = nullptr;
    lv_obj_t *best = nullptr;
    lv_obj_t *splash = nullptr;
    // v2: stats, coin price + block height, big logo with the hashrate (auto-rotating)
    lv_obj_t *stats = nullptr;
    lv_obj_t *price = nullptr;
    lv_obj_t *logoHr = nullptr;
    lv_obj_t *qr = nullptr;      // v2: pool QR link (only in the cycle when a link is set)

    // v2.0.0-alpha.2: price screen with 4..6 coins has two pages; the driver steps through them
    int pricePages() const { return m_pricePages; }
    void setPricePage(int page, const HcLcdData &d); // LVGL mutex held

    // returns false when an object could not be created (caller falls back to the stock screens)
    bool init();
    void update(const HcLcdData &d);
    // v2.1: optional LCD theme sync (default off = Classic hcukOS colours)
    void applyTheme(const char *themeName, bool followWebTheme);           // LVGL mutex held
    void setDefaultLogo(const lv_img_dsc_t *custom); // beta6: user home logo (nullptr = HashChaserUK)
    void setLogo(const lv_img_dsc_t *thumb);   // nullptr = HashChaserUK brand logo
    void setSplash(const lv_img_dsc_t *img);   // image shown on the splash screen
    // beta5: POSSIBLE BLOCK! / NEW BEST alert on the top layer (above every screen); LVGL mutex held
    bool showAlert(const hc::AlertLcd &a, const char *headerRight);
    void hideAlert();
    bool alertShown() const { return m_alert != nullptr; }
    // v2: "HASHING PAUSED" banner on the top layer (pause schedules); LVGL mutex held
    void setPaused(bool paused, const char *info);
    // v2: pool QR link; returns true when a code is shown ("" = none). LVGL mutex held
    bool setQr(const char *url);
    bool qrShown() const { return m_qrOk; }

  private:
    static const int NSCR = 7;
    lv_obj_t *m_hdrRight[NSCR] = {};
    // home
    lv_obj_t *m_hash = nullptr, *m_hashUnit = nullptr, *m_homeSub = nullptr, *m_splitTxt = nullptr;
    lv_obj_t *m_logo = nullptr;
    const lv_img_dsc_t *m_logoSrc = nullptr;
    const lv_img_dsc_t *m_defLogo = nullptr;
    lv_obj_t *m_splitBar = nullptr;
    lv_obj_t *m_seg[STRATUM_MAX_CONN] = {}, *m_segLbl[STRATUM_MAX_CONN] = {};
    lv_obj_t *m_chip[4] = {};
    lv_obj_t *m_sIp = nullptr; // rc.2 (item 1): IP on the stats screen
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
    // v2 screens
    lv_obj_t *m_sHash = nullptr, *m_sHashUnit = nullptr, *m_sSess = nullptr, *m_sAll = nullptr;
    lv_obj_t *m_sAsic = nullptr, *m_sVr = nullptr, *m_sFan = nullptr, *m_sRpm = nullptr;
    lv_obj_t *m_pTitle = nullptr, *m_pVal = nullptr, *m_pUnit = nullptr, *m_pSub = nullptr;
    lv_obj_t *m_pHeight = nullptr, *m_pHSub = nullptr;
    // v2.0.0-alpha.2: multi-coin price rows (3 per page)
    lv_obj_t *m_pP1 = nullptr, *m_pP2 = nullptr, *m_pPage = nullptr;
    lv_obj_t *m_pRow[3] = {}, *m_pRTick[3] = {}, *m_pRPrice[3] = {}, *m_pRCur[3] = {}, *m_pRShare[3] = {}, *m_pRSub[3] = {}, *m_pRH[3] = {};
    int m_pricePage = 0;
    int m_pricePages = 1;
    lv_obj_t *m_lImg = nullptr, *m_lHash = nullptr, *m_lUnit = nullptr;
    lv_obj_t *m_paused = nullptr, *m_pausedTxt = nullptr;
    lv_obj_t *m_qrCanvas = nullptr, *m_qrTxt = nullptr;
    lv_color_t *m_qrBuf = nullptr;
    bool m_qrOk = false;
    bool initV2();
    void updateV2(const HcLcdData &d);
    void setBigLogo(const lv_img_dsc_t *src);

    lv_obj_t *screen(int idx, const char *title);
};

// pure helper (host tested): "162.4" + "T" style split of a difficulty for the big LCD digits
void hcDiffParts(double d, char *num, size_t numLen, char *unit, size_t unitLen);

// pure helper (host tested): split-bar segment widths for every pool in use. Every pool gets a
// minimum width so it is always labelled, the rest is shared by the effective percentages.
int hcSplitWidths(const int *effPermille, int n, int total, int *out);

// pure helper (host tested): coin price text for the big LCD digits (digits and '.' only)
void hcPriceText(double price, char *buf, size_t len);
// pure helper: zoom (256 = 1x) that fits an image of w x h into maxW x maxH, at most 2x
int hcFitZoom(int w, int h, int maxW, int maxH);
