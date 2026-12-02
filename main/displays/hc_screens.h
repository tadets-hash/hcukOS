// hcukOS beta2 - redesigned LCD screens (320x170) in the HashChaserUK brand colours:
// home (total hashrate + split), pools/schedule, temperatures, best shares.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include "lvgl.h"
#include "../hashchaser/hc_service.h"
#include "../stratum/stratum_limits.h"

LV_FONT_DECLARE(hc_font_orb36);
LV_FONT_DECLARE(hc_font_orb20);
LV_FONT_DECLARE(hc_font_raj16);
LV_FONT_DECLARE(hc_font_raj13);
LV_IMG_DECLARE(hc_img_logo);

struct HcLcdPool {
    int pool;         // 1..6
    int role;         // 0 single/primary, 1 locked, 2 overflow, 3 percentage, 4 fallback, 5 dual
    int status;       // hc::PoolStatus
    int effPermille;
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
    bool hcActive = false;
    int mode = 0;          // hc mode (0 single, 1 locked, 2 percent), -1 stock
    float lockGh = 0;
    int nPools = 0;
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

    void init();
    void update(const HcLcdData &d); // call with the LVGL mutex held

  private:
    // header (one per screen)
    lv_obj_t *m_sched[4] = {};
    // home
    lv_obj_t *m_hash = nullptr, *m_hashUnit = nullptr, *m_homeSub = nullptr, *m_splitTxt = nullptr;
    lv_obj_t *m_seg[STRATUM_MAX_CONN] = {}, *m_segLbl[STRATUM_MAX_CONN] = {};
    lv_obj_t *m_splitBar = nullptr;
    lv_obj_t *m_chip[4] = {};
    // pools
    lv_obj_t *m_schedBar = nullptr;
    lv_obj_t *m_row[STRATUM_MAX_CONN] = {};
    lv_obj_t *m_rowNr[STRATUM_MAX_CONN] = {}, *m_rowRole[STRATUM_MAX_CONN] = {}, *m_rowName[STRATUM_MAX_CONN] = {},
             *m_rowGh[STRATUM_MAX_CONN] = {}, *m_rowSt[STRATUM_MAX_CONN] = {}, *m_rowDot[STRATUM_MAX_CONN] = {};
    lv_obj_t *m_noPools = nullptr;
    // temps
    lv_obj_t *m_asic = nullptr, *m_vr = nullptr, *m_asicBar = nullptr, *m_vrBar = nullptr;
    lv_obj_t *m_cell[4] = {};
    lv_obj_t *m_effLine = nullptr, *m_infoLine = nullptr;
    // best
    lv_obj_t *m_bVal[5] = {}, *m_bDate[5] = {}, *m_bPool[5] = {};

    lv_obj_t *screen(int idx, const char *title);
};
