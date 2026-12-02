// hcukOS beta2 - redesigned LCD screens (320x170) in the HashChaserUK brand colours
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_screens.h"

#include <stdio.h>
#include <string.h>

#include "../hashchaser/hc_core.h"
#include "../hashchaser/hc_config.h"
#include "../utils.h"

// palette sampled from hashchaseruk-banner.jpg (same values as the web theme)
#define C_NAVY lv_color_hex(0x031736)
#define C_PANEL lv_color_hex(0x0B1F3F)
#define C_PANEL2 lv_color_hex(0x071A37)
#define C_BAR_BG lv_color_hex(0x02102A)
#define C_GOLD lv_color_hex(0xD3A049)
#define C_GOLD_HI lv_color_hex(0xE7C27A)
#define C_ORANGE lv_color_hex(0xF26A1B)
#define C_ORANGE_DEEP lv_color_hex(0xE75F09)
#define C_TEXT lv_color_hex(0xF6F5F5)
#define C_MUTED lv_color_hex(0xA3B2CC)
#define C_DIM lv_color_hex(0x5A6B8C)
#define C_GREEN lv_color_hex(0x1ED07A)
#define C_RED lv_color_hex(0xE04848)

static const uint32_t SEG_COL[STRATUM_MAX_CONN] = {0xF26A1B, 0xD3A049, 0xF7A35C, 0x8F6A2A, 0xE7C27A, 0x5A6B8C};

static void plain(lv_obj_t *o)
{
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_set_style_outline_width(o, 0, 0);
}

static lv_obj_t *panel(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t border, bool accent = true)
{
    lv_obj_t *p = lv_obj_create(parent);
    plain(p);
    lv_obj_set_pos(p, x, y);
    lv_obj_set_size(p, w, h);
    lv_obj_set_style_radius(p, 6, 0);
    lv_obj_set_style_bg_color(p, C_PANEL, 0);
    lv_obj_set_style_bg_grad_color(p, C_PANEL2, 0);
    lv_obj_set_style_bg_grad_dir(p, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(p, border, 0);
    lv_obj_set_style_border_width(p, 1, 0);
    if (accent) {
        // orange corner ticks, as on the web cards
        for (int i = 0; i < 2; i++) {
            lv_obj_t *t = lv_obj_create(p);
            plain(t);
            lv_obj_set_size(t, 8, 2);
            lv_obj_set_style_radius(t, 0, 0);
            lv_obj_set_style_border_width(t, 0, 0);
            lv_obj_set_style_bg_color(t, C_ORANGE, 0);
            lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
            lv_obj_align(t, i ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, i ? -6 : 6, -1);
        }
    }
    return p;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t col, int x, int y, const char *txt)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, col, 0);
    lv_obj_set_pos(l, x, y);
    lv_label_set_text(l, txt);
    return l;
}

static lv_obj_t *bar(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *b = lv_bar_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, C_BAR_BG, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(b, h / 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(b, C_GOLD, LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(b, C_ORANGE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
    lv_obj_set_style_radius(b, h / 2, LV_PART_INDICATOR);
    lv_bar_set_range(b, 0, 100);
    return b;
}

static void fmtGh(char *buf, size_t len, float gh, const char **unit)
{
    if (gh >= 1000.0f) {
        snprintf(buf, len, "%.2f", gh / 1000.0f);
        *unit = "TH/s";
    } else {
        snprintf(buf, len, "%.0f", gh);
        *unit = "GH/s";
    }
}

static lv_color_t statusColor(int st)
{
    switch (st) {
    case hc::ST_ONLINE: return C_GREEN;
    case hc::ST_ON_BACKUP: return C_GOLD;
    case hc::ST_OFFLINE: return C_RED;
    case hc::ST_REDISTRIBUTED: return C_ORANGE;
    case hc::ST_CONNECTING: return C_MUTED;
    default: return C_DIM;
    }
}

static const char *statusText(int st)
{
    switch (st) {
    case hc::ST_ONLINE: return "Online";
    case hc::ST_ON_BACKUP: return "On backup";
    case hc::ST_OFFLINE: return "Offline";
    case hc::ST_REDISTRIBUTED: return "Redist.";
    case hc::ST_CONNECTING: return "Connecting";
    default: return "Idle";
    }
}

lv_obj_t *HcScreens::screen(int idx, const char *title)
{
    lv_obj_t *s = lv_obj_create(NULL);
    plain(s);
    lv_obj_set_style_bg_color(s, C_NAVY, 0);
    lv_obj_set_style_bg_grad_color(s, lv_color_hex(0x021029), 0);
    lv_obj_set_style_bg_grad_dir(s, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_t *brand = label(s, &hc_font_raj13, C_TEXT, 5, 1, "hcuk#f26a1b OS#");
    lv_label_set_recolor(brand, true);
    label(s, &hc_font_raj13, C_DIM, 52, 1, title);
    m_sched[idx] = label(s, &hc_font_raj13, C_GOLD, 0, 1, "");
    lv_obj_set_width(m_sched[idx], 170);
    lv_obj_set_style_text_align(m_sched[idx], LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(m_sched[idx], LV_LABEL_LONG_DOT);
    lv_obj_set_pos(m_sched[idx], 320 - 5 - 170, 1);
    return s;
}

void HcScreens::init()
{
    // ------------------------------------------------------------------ home
    home = screen(0, "HOME");
    lv_obj_t *a = panel(home, 4, 18, 200, 82, C_ORANGE);
    label(a, &hc_font_raj13, C_GOLD, 9, 5, "TOTAL HASHRATE");
    m_hash = label(a, &hc_font_orb36, C_TEXT, 8, 22, "--");
    m_hashUnit = label(a, &hc_font_raj16, C_GOLD, 0, 38, "TH/s");
    m_homeSub = label(a, &hc_font_raj13, C_MUTED, 9, 63, "");
    lv_obj_set_width(m_homeSub, 186);
    lv_label_set_long_mode(m_homeSub, LV_LABEL_LONG_DOT);

    lv_obj_t *b = panel(home, 208, 18, 108, 82, C_GOLD);
    lv_obj_t *img = lv_img_create(b);
    lv_img_set_src(img, &hc_img_logo);
    lv_obj_align(img, LV_ALIGN_CENTER, 0, 1);

    lv_obj_t *c = panel(home, 4, 104, 312, 38, C_GOLD);
    label(c, &hc_font_raj13, C_MUTED, 8, 2, "HASHRATE SPLIT");
    m_splitTxt = label(c, &hc_font_raj13, C_GOLD, 0, 2, "");
    lv_obj_set_width(m_splitTxt, 200);
    lv_obj_set_style_text_align(m_splitTxt, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(m_splitTxt, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(m_splitTxt, 312 - 8 - 200, 2);
    m_splitBar = lv_obj_create(c);
    plain(m_splitBar);
    lv_obj_set_pos(m_splitBar, 6, 18);
    lv_obj_set_size(m_splitBar, 298, 15);
    lv_obj_set_style_radius(m_splitBar, 4, 0);
    lv_obj_set_style_clip_corner(m_splitBar, true, 0);
    lv_obj_set_style_border_width(m_splitBar, 0, 0);
    lv_obj_set_style_bg_color(m_splitBar, C_BAR_BG, 0);
    lv_obj_set_style_bg_opa(m_splitBar, LV_OPA_COVER, 0);
    for (int i = 0; i < STRATUM_MAX_CONN; i++) {
        m_seg[i] = lv_obj_create(m_splitBar);
        plain(m_seg[i]);
        lv_obj_set_style_radius(m_seg[i], 0, 0);
        lv_obj_set_style_border_width(m_seg[i], 0, 0);
        lv_obj_set_style_bg_color(m_seg[i], lv_color_hex(SEG_COL[i]), 0);
        lv_obj_set_style_bg_opa(m_seg[i], LV_OPA_COVER, 0);
        lv_obj_set_size(m_seg[i], 0, 15);
        m_segLbl[i] = label(m_seg[i], &hc_font_raj13, lv_color_hex(0x1A0A02), 0, 0, "");
        lv_obj_align(m_segLbl[i], LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_add_flag(m_seg[i], LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_t *row = lv_obj_create(home);
    plain(row);
    lv_obj_set_pos(row, 4, 146);
    lv_obj_set_size(row, 312, 22);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 4, 0);
    for (int i = 0; i < 4; i++) {
        m_chip[i] = lv_label_create(row);
        lv_obj_set_style_text_font(m_chip[i], &hc_font_raj13, 0);
        lv_obj_set_style_text_color(m_chip[i], C_TEXT, 0);
        lv_obj_set_style_border_color(m_chip[i], i == 3 ? C_ORANGE : C_GOLD, 0);
        lv_obj_set_style_border_width(m_chip[i], 1, 0);
        lv_obj_set_style_radius(m_chip[i], 10, 0);
        lv_obj_set_style_pad_hor(m_chip[i], 6, 0);
        lv_obj_set_style_pad_ver(m_chip[i], 2, 0);
        lv_obj_set_style_bg_color(m_chip[i], C_PANEL, 0);
        lv_obj_set_style_bg_opa(m_chip[i], LV_OPA_COVER, 0);
        lv_label_set_recolor(m_chip[i], true);
        lv_label_set_text(m_chip[i], "");
    }

    // ------------------------------------------------------------------ pools / schedule
    pools = screen(1, "POOLS");
    lv_obj_t *sb = panel(pools, 4, 18, 312, 21, C_ORANGE, false);
    m_schedBar = label(sb, &hc_font_raj13, C_TEXT, 7, 2, "");
    lv_obj_set_width(m_schedBar, 298);
    lv_label_set_long_mode(m_schedBar, LV_LABEL_LONG_DOT);
    lv_label_set_recolor(m_schedBar, true);
    for (int i = 0; i < STRATUM_MAX_CONN; i++) {
        lv_obj_t *r = panel(pools, 4, 43 + i * 21, 312, 19, C_DIM, false);
        lv_obj_set_style_border_color(r, lv_color_hex(0x284573), 0);
        m_row[i] = r;
        m_rowNr[i] = label(r, &hc_font_raj16, C_ORANGE, 6, 0, "");
        m_rowRole[i] = label(r, &hc_font_raj13, C_GOLD, 26, 2, "");
        m_rowName[i] = label(r, &hc_font_raj16, C_TEXT, 92, 0, "");
        lv_obj_set_width(m_rowName[i], 94);
        lv_label_set_long_mode(m_rowName[i], LV_LABEL_LONG_DOT);
        m_rowGh[i] = label(r, &hc_font_raj16, C_TEXT, 0, 0, "");
        lv_obj_set_width(m_rowGh[i], 66);
        lv_obj_set_style_text_align(m_rowGh[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(m_rowGh[i], 188, 0);
        m_rowDot[i] = lv_obj_create(r);
        plain(m_rowDot[i]);
        lv_obj_set_size(m_rowDot[i], 6, 6);
        lv_obj_set_style_radius(m_rowDot[i], 3, 0);
        lv_obj_set_style_border_width(m_rowDot[i], 0, 0);
        lv_obj_set_pos(m_rowDot[i], 260, 6);
        m_rowSt[i] = label(r, &hc_font_raj13, C_MUTED, 0, 2, "");
        lv_obj_set_width(m_rowSt[i], 42);
        lv_obj_set_pos(m_rowSt[i], 268, 2);
        lv_label_set_long_mode(m_rowSt[i], LV_LABEL_LONG_CLIP);
        lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
    }
    m_noPools = label(pools, &hc_font_raj16, C_MUTED, 10, 80, "No pool configured");

    // ------------------------------------------------------------------ temperatures
    temps = screen(2, "TEMPS");
    lv_obj_t *pa = panel(temps, 4, 18, 102, 86, C_GOLD);
    label(pa, &hc_font_raj13, C_GOLD, 8, 4, "ASIC");
    m_asic = label(pa, &hc_font_orb36, C_TEXT, 6, 22, "--");
    label(pa, &hc_font_raj16, C_GOLD, 80, 22, "\xC2\xB0" "C");
    m_asicBar = bar(pa, 8, 70, 84, 7);
    lv_obj_t *pv = panel(temps, 110, 18, 102, 86, C_GOLD);
    label(pv, &hc_font_raj13, C_GOLD, 8, 4, "VR");
    m_vr = label(pv, &hc_font_orb36, C_TEXT, 6, 22, "--");
    label(pv, &hc_font_raj16, C_GOLD, 80, 22, "\xC2\xB0" "C");
    m_vrBar = bar(pv, 8, 70, 84, 7);
    lv_obj_t *pc = panel(temps, 216, 18, 100, 86, C_GOLD);
    for (int i = 0; i < 4; i++) {
        m_cell[i] = label(pc, &hc_font_raj16, C_TEXT, 7, 3 + i * 20, "");
        lv_label_set_recolor(m_cell[i], true);
    }
    lv_obj_t *pe = panel(temps, 4, 108, 312, 28, C_ORANGE);
    m_effLine = label(pe, &hc_font_raj16, C_TEXT, 8, 4, "");
    lv_label_set_recolor(m_effLine, true);
    lv_obj_t *pi = panel(temps, 4, 140, 312, 27, C_GOLD, false);
    m_infoLine = label(pi, &hc_font_raj13, C_MUTED, 8, 5, "");
    lv_obj_set_width(m_infoLine, 298);
    lv_label_set_long_mode(m_infoLine, LV_LABEL_LONG_DOT);
    lv_label_set_recolor(m_infoLine, true);

    // ------------------------------------------------------------------ best shares
    best = screen(3, "BEST SHARES");
    static const char *names[5] = {"ALL TIME", "1 YEAR", "1 MONTH", "1 WEEK", "1 DAY"};
    for (int i = 0; i < 5; i++) {
        lv_obj_t *r = panel(best, 4, 18 + i * 30, 312, 28, i == 0 ? C_GOLD_HI : C_GOLD, i == 0);
        if (i == 0) {
            lv_obj_set_style_bg_color(r, lv_color_hex(0x2A2414), 0);
            lv_obj_set_style_bg_grad_color(r, C_PANEL2, 0);
        }
        label(r, &hc_font_raj13, i == 0 ? C_GOLD_HI : C_GOLD, 8, 6, names[i]);
        m_bVal[i] = label(r, &hc_font_orb20, i == 0 ? C_GOLD_HI : C_TEXT, 70, 2, "--");
        m_bDate[i] = label(r, &hc_font_raj13, C_TEXT, 158, 6, "");
        m_bPool[i] = label(r, &hc_font_raj13, C_TEXT, 0, 6, "");
        lv_obj_set_width(m_bPool[i], 74);
        lv_obj_set_style_text_align(m_bPool[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(m_bPool[i], LV_LABEL_LONG_DOT);
        lv_obj_set_pos(m_bPool[i], 312 - 8 - 74, 6);
    }
}

static const char *roleText(const HcLcdPool &p, char *buf, size_t len)
{
    switch (p.role) {
    case 1: return p.onBackup ? "LOCK BKP" : "LOCKED";
    case 2: return p.onBackup ? "OVFL BKP" : "OVERFLOW";
    case 3: snprintf(buf, len, "%d%%%s", (p.effPermille + 5) / 10, p.onBackup ? " BKP" : ""); return buf;
    case 4: return "FALLBACK";
    case 5: snprintf(buf, len, "%d%%", (p.effPermille + 5) / 10); return buf;
    default: return p.onBackup ? "BACKUP" : "PRIMARY";
    }
}

void HcScreens::update(const HcLcdData &d)
{
    if (!home) return;
    char buf[96], v[24];
    const char *unit = "";

    // header: schedule / safe mode
    const char *sched = d.sched[0] ? d.sched : (d.hcActive ? "BASE SETTINGS" : "STOCK POOLS");
    for (int i = 0; i < 4; i++) {
        lv_label_set_text(m_sched[i], sched);
        lv_obj_set_style_text_color(m_sched[i], d.sched[0] ? C_ORANGE : C_GOLD, 0);
    }

    // ---------------- home
    fmtGh(v, sizeof(v), d.hashGh, &unit);
    lv_label_set_text(m_hash, v);
    lv_label_set_text(m_hashUnit, unit);
    lv_obj_align_to(m_hashUnit, m_hash, LV_ALIGN_OUT_RIGHT_BOTTOM, 4, -4);
    float eff = d.hashGh > 1 ? d.powerW / (d.hashGh / 1000.0f) : 0;
    snprintf(buf, sizeof(buf), "%.0fW \xC2\xB7 %.1f J/TH \xC2\xB7 %llu/%llu", d.powerW, eff, (unsigned long long) d.accepted,
             (unsigned long long) d.rejected);
    lv_label_set_text(m_homeSub, buf);

    if (d.mode == hc::MODE_LOCKED && d.nPools >= 2) {
        snprintf(buf, sizeof(buf), "POOL %d LOCKED \xC2\xB7 EXTRA TO POOL %d", d.pools[0].pool, d.pools[1].pool);
    } else if (d.mode == hc::MODE_PERCENT) {
        snprintf(buf, sizeof(buf), "PERCENTAGE \xC2\xB7 %d POOLS", d.nPools);
    } else if (d.nPools > 1) {
        snprintf(buf, sizeof(buf), "DUAL POOL");
    } else {
        snprintf(buf, sizeof(buf), "SINGLE POOL");
    }
    lv_label_set_text(m_splitTxt, buf);
    int x = 0;
    int shown = 0;
    int lastNz = -1;
    for (int i = 0; i < d.nPools && i < STRATUM_MAX_CONN; i++)
        if (d.nPools == 1 || d.pools[i].effPermille > 0) lastNz = i;
    for (int i = 0; i < STRATUM_MAX_CONN; i++) {
        int w = 0;
        if (i < d.nPools) {
            int pm = d.nPools == 1 ? 1000 : d.pools[i].effPermille;
            w = (int) (298L * pm / 1000);
            if (i == lastNz && shown > 0) w = 298 - x; // fill rounding gap
        }
        if (w <= 0) {
            lv_obj_add_flag(m_seg[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(m_seg[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(m_seg[i], x, 0);
        lv_obj_set_size(m_seg[i], w, 15);
        lv_obj_set_style_bg_color(m_seg[i], lv_color_hex(SEG_COL[i % STRATUM_MAX_CONN]), 0);
        fmtGh(v, sizeof(v), d.pools[i].gh, &unit);
        if (w >= 70) snprintf(buf, sizeof(buf), "P%d  %s", d.pools[i].pool, v);
        else if (w >= 22) snprintf(buf, sizeof(buf), "P%d", d.pools[i].pool);
        else buf[0] = 0;
        lv_label_set_text(m_segLbl[i], buf);
        x += w;
        shown++;
    }

    snprintf(buf, sizeof(buf), "#d3a049 ASIC# %.0f\xC2\xB0" "C", d.asicT);
    lv_label_set_text(m_chip[0], buf);
    snprintf(buf, sizeof(buf), "#d3a049 VR# %.0f\xC2\xB0" "C", d.vrT);
    lv_label_set_text(m_chip[1], buf);
    snprintf(buf, sizeof(buf), "#d3a049 BD# %s", d.bestSession[0] ? d.bestSession : "-");
    lv_label_set_text(m_chip[2], buf);
    snprintf(buf, sizeof(buf), "#f26a1b IP# %s", d.ip[0] ? d.ip : "-");
    lv_label_set_text(m_chip[3], buf);

    // ---------------- pools
    {
        const char *modeTxt = d.mode == hc::MODE_LOCKED ? "locked + overflow"
                              : d.mode == hc::MODE_PERCENT ? "percentage split"
                              : d.hcActive ? "single pool" : "stock pool mode";
        if (d.mode == hc::MODE_LOCKED && d.lockGh > 0) {
            snprintf(buf, sizeof(buf), "#f26a1b %s#  %d MHz \xC2\xB7 %d mV \xC2\xB7 P1 lock %.2f TH/s", sched, d.freq,
                     d.mv, d.lockGh / 1000.0f);
        } else {
            snprintf(buf, sizeof(buf), "#f26a1b %s#  %d MHz \xC2\xB7 %d mV \xC2\xB7 %s", sched, d.freq, d.mv, modeTxt);
        }
        lv_label_set_text(m_schedBar, buf);
    }
    for (int i = 0; i < STRATUM_MAX_CONN; i++) {
        if (i >= d.nPools) {
            lv_obj_add_flag(m_row[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        const HcLcdPool &p = d.pools[i];
        lv_obj_clear_flag(m_row[i], LV_OBJ_FLAG_HIDDEN);
        snprintf(v, sizeof(v), "P%d", p.pool);
        lv_label_set_text(m_rowNr[i], v);
        lv_label_set_text(m_rowRole[i], roleText(p, v, sizeof(v)));
        lv_obj_set_style_text_color(m_rowRole[i], p.role == 1 ? C_ORANGE : C_GOLD, 0);
        lv_label_set_text(m_rowName[i], p.name[0] ? p.name : "-");
        fmtGh(v, sizeof(v), p.gh, &unit);
        snprintf(buf, sizeof(buf), "%s %s", v, unit[0] == 'T' ? "TH" : "GH");
        lv_label_set_text(m_rowGh[i], buf);
        lv_obj_set_style_bg_color(m_rowDot[i], statusColor(p.status), 0);
        lv_obj_set_style_bg_opa(m_rowDot[i], LV_OPA_COVER, 0);
        const char *st = statusText(p.status);
        // short forms for the 32 px status column
        if (p.status == hc::ST_ON_BACKUP) st = "Backup";
        else if (p.status == hc::ST_CONNECTING) st = "Conn.";
        lv_label_set_text(m_rowSt[i], st);
        lv_obj_set_style_text_color(m_rowSt[i], statusColor(p.status), 0);
        lv_obj_set_style_border_color(m_row[i], i == 0 && p.role == 1 ? C_ORANGE : lv_color_hex(0x284573), 0);
    }
    if (d.nPools > 0) lv_obj_add_flag(m_noPools, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(m_noPools, LV_OBJ_FLAG_HIDDEN);

    // ---------------- temperatures
    snprintf(v, sizeof(v), "%.0f", d.asicT);
    lv_label_set_text(m_asic, v);
    snprintf(v, sizeof(v), "%.0f", d.vrT);
    lv_label_set_text(m_vr, v);
    int ap = (int) ((d.asicT - 30.0f) * 100.0f / 60.0f);   // 30..90 C
    int vp = (int) ((d.vrT - 30.0f) * 100.0f / 80.0f);     // 30..110 C
    lv_bar_set_value(m_asicBar, ap < 0 ? 0 : (ap > 100 ? 100 : ap), LV_ANIM_OFF);
    lv_bar_set_value(m_vrBar, vp < 0 ? 0 : (vp > 100 ? 100 : vp), LV_ANIM_OFF);
    snprintf(buf, sizeof(buf), "#d3a049 FAN# %d%%", d.fanPct);
    lv_label_set_text(m_cell[0], buf);
    snprintf(buf, sizeof(buf), "#d3a049 PWR# %.1fW", d.powerW);
    lv_label_set_text(m_cell[1], buf);
    snprintf(buf, sizeof(buf), "#d3a049 MHz# %d", d.freq);
    lv_label_set_text(m_cell[2], buf);
    snprintf(buf, sizeof(buf), "#d3a049 mV# %d", d.mv);
    lv_label_set_text(m_cell[3], buf);
    fmtGh(v, sizeof(v), d.hashGh, &unit);
    snprintf(buf, sizeof(buf), "#d3a049 EFFICIENCY# %.1f J/TH   #d3a049 HASHRATE# %s %s", eff, v, unit);
    lv_label_set_text(m_effLine, buf);
    snprintf(buf, sizeof(buf), "#d3a049 FAN# %d RPM  \xC2\xB7  #d3a049 UP# %s  \xC2\xB7  #d3a049 SHARES# %llu/%llu", d.fanRpm, d.uptime,
             (unsigned long long) d.accepted, (unsigned long long) d.rejected);
    lv_label_set_text(m_infoLine, buf);

    // ---------------- best shares (rows: all time, year, month, week, day)
    static const int order[5] = {4, 3, 2, 1, 0};
    static const char *mon[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    for (int r = 0; r < 5; r++) {
        int i = order[r];
        double diff = d.best.diff[i];
        if (diff <= 0) {
            lv_label_set_text(m_bVal[r], "--");
            lv_label_set_text(m_bDate[r], "");
            lv_label_set_text(m_bPool[r], "");
            continue;
        }
        suffixString((uint64_t) diff, v, sizeof(v), 3);
        lv_label_set_text(m_bVal[r], v);
        if (d.best.ts[i]) {
            hc::LocalTime lt = hc::ukLocal((int64_t) d.best.ts[i]);
            snprintf(buf, sizeof(buf), "%d %s %d, %02d:%02d", lt.day, mon[(lt.month + 11) % 12], lt.year % 100,
                     lt.minuteOfDay / 60, lt.minuteOfDay % 60);
        } else {
            snprintf(buf, sizeof(buf), "before hcukOS");
        }
        lv_label_set_text(m_bDate[r], buf);
        lv_label_set_text(m_bPool[r], d.bestPoolName[i]);
    }
}
