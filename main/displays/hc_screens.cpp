// hcukOS beta4 - branded LCD screens (320x170), see hc_screens.h
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_screens.h"
#include "ui.h" // rc.4: ui_font_OpenSansBold14
#include "../hashchaser/hc_price.h"

#include <stdio.h>
#include <string.h>

#include "../hashchaser/hc_core.h"
#include "../otp/qrcodegen.h"
#include "../utils.h"

// palette sampled from hashchaseruk-banner.jpg (same values as the web theme)

// rc2: last theme applied, so overlays created later (alerts, paused banner) get the same colours
static char s_themeName[24] = "hcukos";
static bool s_followTheme = false;

#define C_NAVY lv_color_hex(0x031736)
#define C_NAVY_DEEP lv_color_hex(0x021029)
#define C_PANEL lv_color_hex(0x0B1F3F)
#define C_PANEL2 lv_color_hex(0x071A37)
#define C_BAR_BG lv_color_hex(0x02102A)
#define C_GOLD lv_color_hex(0xD3A049)
#define C_GOLD_HI lv_color_hex(0xE7C27A)
#define C_ORANGE lv_color_hex(0xF26A1B)
#define C_TEXT lv_color_hex(0xF6F5F5)
#define C_MUTED lv_color_hex(0xA3B2CC)
#define C_DIM lv_color_hex(0x5A6B8C)
#define C_LINE lv_color_hex(0x284573)
#define C_GREEN lv_color_hex(0x1ED07A)
#define C_RED lv_color_hex(0xE04848)

// split colours per pool (same order as the web UI)
static const uint32_t SEG_COL[STRATUM_MAX_CONN] = {0xF26A1B, 0xD3A049, 0x4F8FD8, 0x3FB98A, 0xC65BD6, 0xE0E0E0};
static const int SPLIT_W = 298;
static const int SPLIT_H = 15;

int hcSplitWidths(const int *eff, int n, int total, int *out)
{
    if (n <= 0) return 0;
    if (n == 1) {
        out[0] = total;
        return 1;
    }
    int minW = n <= 3 ? 40 : (n == 4 ? 34 : 26);
    if (minW * n > total) minW = total / n;
    int rest = total - minW * n;
    long sum = 0;
    for (int i = 0; i < n; i++) sum += eff[i] > 0 ? eff[i] : 0;
    int used = 0;
    for (int i = 0; i < n; i++) {
        int e = eff[i] > 0 ? eff[i] : 0;
        int extra = sum > 0 ? (int) ((long) rest * e / sum) : rest / n;
        out[i] = minW + extra;
        used += out[i];
    }
    // rounding: give the remainder to the largest share
    int big = 0;
    for (int i = 1; i < n; i++)
        if (eff[i] > eff[big]) big = i;
    out[big] += total - used;
    return n;
}

static void plain(lv_obj_t *o)
{
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_set_style_outline_width(o, 0, 0);
}

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t bg, int radius)
{
    lv_obj_t *t = lv_obj_create(parent);
    if (!t) return nullptr;
    plain(t);
    lv_obj_set_pos(t, x, y);
    lv_obj_set_size(t, w, h);
    lv_obj_set_style_radius(t, radius, 0);
    lv_obj_set_style_border_width(t, 0, 0);
    lv_obj_set_style_bg_color(t, bg, 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    return t;
}

static lv_obj_t *panel(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t border, bool accent = true)
{
    lv_obj_t *p = lv_obj_create(parent);
    if (!p) return nullptr;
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
        // orange corner ticks on the top and bottom edge, as in the mockups / web cards
        for (int i = 0; i < 4; i++) {
            lv_obj_t *t = lv_obj_create(p);
            if (!t) return nullptr;
            plain(t);
            lv_obj_set_size(t, 8, 2);
            lv_obj_set_style_radius(t, 0, 0);
            lv_obj_set_style_border_width(t, 0, 0);
            lv_obj_set_style_bg_color(t, C_ORANGE, 0);
            lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
            lv_obj_add_flag(t, LV_OBJ_FLAG_IGNORE_LAYOUT);
            static const lv_align_t al[4] = {LV_ALIGN_TOP_LEFT, LV_ALIGN_TOP_RIGHT, LV_ALIGN_BOTTOM_LEFT,
                                             LV_ALIGN_BOTTOM_RIGHT};
            lv_obj_align(t, al[i], (i & 1) ? -6 : 6, (i < 2) ? -1 : 1);
        }
    }
    return p;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t col, int x, int y, const char *txt)
{
    lv_obj_t *l = lv_label_create(parent);
    if (!l) return nullptr;
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, col, 0);
    lv_obj_set_pos(l, x, y);
    lv_label_set_text(l, txt);
    return l;
}

static lv_obj_t *bar(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *b = lv_bar_create(parent);
    if (!b) return nullptr;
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

static lv_obj_t *chip(lv_obj_t *parent, lv_color_t border)
{
    lv_obj_t *c = lv_label_create(parent);
    if (!c) return nullptr;
    lv_obj_set_style_text_font(c, &hc_font_raj13, 0);
    lv_obj_set_style_text_color(c, C_TEXT, 0);
    lv_obj_set_style_bg_color(c, C_PANEL, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(c, border, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_radius(c, 9, 0);
    lv_obj_set_style_pad_hor(c, 6, 0);
    lv_obj_set_style_pad_ver(c, 2, 0);
    lv_label_set_recolor(c, true);
    lv_label_set_text(c, "");
    return c;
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

static const char *statusShort(int st)
{
    switch (st) {
    case hc::ST_ONLINE: return "Online";
    case hc::ST_ON_BACKUP: return "Backup";
    case hc::ST_OFFLINE: return "Offline";
    case hc::ST_REDISTRIBUTED: return "Redist.";
    case hc::ST_CONNECTING: return "Conn.";
    default: return "Idle";
    }
}

lv_obj_t *HcScreens::screen(int idx, const char *title)
{
    lv_obj_t *s = lv_obj_create(NULL);
    if (!s) return nullptr;
    plain(s);
    lv_obj_set_style_bg_color(s, C_NAVY, 0);
    lv_obj_set_style_bg_grad_color(s, C_NAVY_DEEP, 0);
    lv_obj_set_style_bg_grad_dir(s, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s, 0, 0);
    lv_obj_t *brand = label(s, &hc_font_raj13, C_TEXT, 5, 1, "hcuk#f26a1b OS#");
    if (!brand) return nullptr;
    lv_label_set_recolor(brand, true);
    label(s, &hc_font_raj13, C_DIM, 52, 1, title);
    m_hdrRight[idx] = label(s, &hc_font_raj13, C_GOLD, 0, 1, "");
    if (!m_hdrRight[idx]) return nullptr;
    lv_obj_set_width(m_hdrRight[idx], 200);
    lv_obj_set_style_text_align(m_hdrRight[idx], LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(m_hdrRight[idx], LV_LABEL_LONG_DOT);
    lv_label_set_recolor(m_hdrRight[idx], true);
    lv_obj_set_pos(m_hdrRight[idx], 320 - 5 - 200, 1);
    return s;
}

#define NN(x)                                                                                                         \
    do {                                                                                                              \
        if (!(x)) return false;                                                                                       \
    } while (0)

bool HcScreens::init()
{
    // ------------------------------------------------------------------ home (v1 miner screen)
    NN(home = screen(0, "HOME"));
    lv_obj_t *a = panel(home, 4, 18, 200, 84, C_ORANGE);
    NN(a);
    NN(label(a, &hc_font_raj13, C_GOLD, 9, 5, "TOTAL HASHRATE"));
    NN(m_hash = label(a, &hc_font_orb36, C_TEXT, 8, 22, "--"));
    NN(m_hashUnit = label(a, &hc_font_raj16, C_GOLD, 0, 38, "TH/s"));
    NN(m_homeSub = label(a, &hc_font_raj13, C_MUTED, 9, 64, ""));
    lv_obj_set_width(m_homeSub, 186);
    lv_label_set_long_mode(m_homeSub, LV_LABEL_LONG_DOT);

    lv_obj_t *b = panel(home, 208, 18, 108, 84, C_GOLD);
    NN(b);
    NN(m_logo = lv_img_create(b));
    lv_img_set_src(m_logo, &hc_img_logo);
    m_logoSrc = &hc_img_logo;
    lv_obj_align(m_logo, LV_ALIGN_CENTER, 0, 0);

    lv_obj_t *c = panel(home, 4, 106, 312, 40, C_GOLD);
    NN(c);
    NN(label(c, &hc_font_raj13, C_MUTED, 8, 2, "HASHRATE SPLIT"));
    NN(m_splitTxt = label(c, &hc_font_raj13, C_GOLD, 0, 2, ""));
    lv_obj_set_width(m_splitTxt, 200);
    lv_obj_set_style_text_align(m_splitTxt, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(m_splitTxt, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(m_splitTxt, 312 - 8 - 200, 2);
    NN(m_splitBar = box(c, 6, 19, SPLIT_W, SPLIT_H, C_BAR_BG, 4));
    lv_obj_set_style_clip_corner(m_splitBar, true, 0);
    for (int i = 0; i < STRATUM_MAX_CONN; i++) {
        NN(m_seg[i] = box(m_splitBar, 0, 0, 10, SPLIT_H, lv_color_hex(SEG_COL[i]), 0));
        lv_obj_set_style_border_side(m_seg[i], LV_BORDER_SIDE_RIGHT, 0);
        lv_obj_set_style_border_color(m_seg[i], C_BAR_BG, 0);
        lv_obj_set_style_border_width(m_seg[i], 1, 0);
        NN(m_segLbl[i] = label(m_seg[i], &hc_font_raj13, C_NAVY, 0, 0, ""));
        lv_obj_align(m_segLbl[i], LV_ALIGN_LEFT_MID, 4, 0);
        lv_obj_add_flag(m_seg[i], LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_t *row = lv_obj_create(home);
    NN(row);
    plain(row);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_pos(row, 4, 149);
    lv_obj_set_size(row, 312, 20);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 4, 0);
    for (int i = 0; i < 4; i++) {
        NN(m_chip[i] = chip(row, i == 3 ? C_ORANGE : C_GOLD));
    }

    // ------------------------------------------------------------------ pools
    NN(pools = screen(1, "POOLS"));
    lv_obj_t *sb = panel(pools, 4, 17, 312, 19, C_ORANGE, false);
    NN(sb);
    NN(m_schedBar = label(sb, &hc_font_raj13, C_TEXT, 7, 1, ""));
    lv_label_set_recolor(m_schedBar, true);
    lv_obj_set_width(m_schedBar, 298);
    lv_label_set_long_mode(m_schedBar, LV_LABEL_LONG_DOT);
    for (int i = 0; i < STRATUM_MAX_CONN; i++) {
        lv_obj_t *r = panel(pools, 4, 38 + i * 22, 312, 20, C_LINE, false);
        NN(r);
        m_row[i] = r;
        lv_obj_set_style_radius(r, 4, 0);
        NN(m_rowNr[i] = label(r, &hc_font_raj16, C_ORANGE, 6, 0, ""));
        NN(m_rowPct[i] = label(r, &hc_font_raj13, C_GOLD, 30, 2, ""));
        NN(m_rowName[i] = label(r, &hc_font_raj16, C_TEXT, 90, 0, ""));
        // rc.2: one line only (names with spaces such as "Justice for Fury" wrapped into the next row)
        lv_obj_set_size(m_rowName[i], 100, lv_font_get_line_height(&hc_font_raj16));
        lv_label_set_long_mode(m_rowName[i], LV_LABEL_LONG_CLIP);
        NN(m_rowGh[i] = label(r, &hc_font_raj16, C_TEXT, 0, 0, ""));
        lv_obj_set_width(m_rowGh[i], 56);
        lv_obj_set_style_text_align(m_rowGh[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(m_rowGh[i], 192, 0);
        NN(m_rowDot[i] = box(r, 254, 7, 6, 6, C_GREEN, 3));
        NN(m_rowSt[i] = label(r, &hc_font_raj13, C_GREEN, 262, 2, ""));
        lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
    }
    NN(m_noPools = label(pools, &hc_font_raj16, C_MUTED, 10, 60, "No pool configured"));

    // ------------------------------------------------------------------ temperatures
    NN(temps = screen(2, "TEMPS"));
    lv_obj_t *t1 = panel(temps, 4, 18, 98, 72, C_ORANGE);
    NN(t1);
    NN(label(t1, &hc_font_raj13, C_GOLD, 8, 3, "ASIC"));
    NN(m_asic = label(t1, &hc_font_orb36, C_TEXT, 8, 17, "--"));
    NN(label(t1, &hc_font_raj13, C_GOLD, 78, 20, "\xC2\xB0" "C"));
    NN(m_asicBar = bar(t1, 8, 60, 80, 5));
    lv_obj_t *t2 = panel(temps, 106, 18, 98, 72, C_GOLD);
    NN(t2);
    NN(label(t2, &hc_font_raj13, C_GOLD, 8, 3, "VR"));
    NN(m_vr = label(t2, &hc_font_orb36, C_TEXT, 8, 17, "--"));
    NN(label(t2, &hc_font_raj13, C_GOLD, 78, 20, "\xC2\xB0" "C"));
    NN(m_vrBar = bar(t2, 8, 60, 80, 5));
    lv_obj_t *t3 = panel(temps, 208, 18, 108, 72, C_GOLD);
    NN(t3);
    for (int i = 0; i < 4; i++) {
        NN(m_cell[i] = label(t3, &hc_font_raj16, C_TEXT, 8, 2 + i * 17, ""));
        lv_label_set_recolor(m_cell[i], true);
    }
    lv_obj_t *t4 = panel(temps, 4, 94, 312, 34, C_ORANGE);
    NN(t4);
    NN(m_effLine = label(t4, &hc_font_raj16, C_TEXT, 8, 7, ""));
    lv_label_set_recolor(m_effLine, true);
    lv_obj_t *t5 = panel(temps, 4, 132, 312, 34, C_GOLD, false);
    NN(t5);
    NN(m_infoLine = label(t5, &hc_font_raj13, C_MUTED, 8, 9, ""));
    lv_label_set_recolor(m_infoLine, true);
    lv_obj_set_width(m_infoLine, 298);
    lv_label_set_long_mode(m_infoLine, LV_LABEL_LONG_DOT);

    // ------------------------------------------------------------------ best shares
    NN(best = screen(3, "BEST SHARES"));
    static const char *names[5] = {"ALL TIME", "1 YEAR", "1 MONTH", "1 WEEK", "1 DAY"};
    for (int r = 0; r < 5; r++) {
        lv_obj_t *p = panel(best, 4, 18 + r * 30, 312, 27, r == 0 ? C_ORANGE : C_GOLD, r == 0);
        NN(p);
        if (r == 0) {
            lv_obj_set_style_bg_color(p, lv_color_hex(0x2A2410), 0);
            lv_obj_set_style_bg_grad_color(p, C_PANEL2, 0);
        }
        NN(label(p, &hc_font_raj13, r == 0 ? C_GOLD_HI : C_GOLD, 8, 5, names[r]));
        NN(m_bVal[r] = label(p, &hc_font_orb20, r == 0 ? C_GOLD_HI : C_TEXT, 74, 1, "--"));
        NN(m_bDate[r] = label(p, &hc_font_raj13, C_MUTED, 166, 5, ""));
        NN(m_bPool[r] = label(p, &hc_font_raj13, C_TEXT, 0, 5, ""));
        lv_obj_set_width(m_bPool[r], 54);
        lv_obj_set_style_text_align(m_bPool[r], LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(m_bPool[r], LV_LABEL_LONG_DOT);
        lv_obj_set_pos(m_bPool[r], 312 - 8 - 54, 5);
    }

    // ------------------------------------------------------------------ uploaded image (splash)
    splash = lv_obj_create(NULL);
    NN(splash);
    plain(splash);
    lv_obj_set_style_bg_color(splash, C_NAVY, 0);
    lv_obj_set_style_bg_opa(splash, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(splash, 0, 0);
    NN(m_splashImg = lv_img_create(splash));
    lv_obj_set_pos(m_splashImg, 0, 0);
    lv_img_set_src(m_splashImg, &hc_img_logo);
    lv_obj_align(m_splashImg, LV_ALIGN_CENTER, 0, 0);
    return initV2();
}

void HcScreens::setDefaultLogo(const lv_img_dsc_t *custom)
{
    m_defLogo = custom;
    setLogo(nullptr);
    setBigLogo(custom ? custom : &hc_img_logo);
}

void HcScreens::setLogo(const lv_img_dsc_t *thumb)
{
    const lv_img_dsc_t *src = thumb ? thumb : (m_defLogo ? m_defLogo : &hc_img_logo);
    if (!m_logo) return;
    if (src != m_logoSrc) {
        lv_img_set_src(m_logo, src);
        lv_obj_align(m_logo, LV_ALIGN_CENTER, 0, 0);
        m_logoSrc = src;
    } else {
        lv_obj_invalidate(m_logo); // same buffer, maybe new pixels
    }
}

void HcScreens::setSplash(const lv_img_dsc_t *img)
{
    if (!m_splashImg) return;
    lv_img_set_src(m_splashImg, img ? img : &hc_img_logo);
    lv_obj_align(m_splashImg, LV_ALIGN_CENTER, 0, 0);
    lv_obj_invalidate(m_splashImg);
}

void HcScreens::update(const HcLcdData &d)
{
    char buf[96];
    char v[24];
    const char *unit = "";

    // header: schedule / safe mode + UK clock
    if (d.safeMode) snprintf(buf, sizeof(buf), "#e04848 SAFE MODE#%s%s", d.clock[0] ? "  " : "", d.clock);
    else if (d.sched[0]) snprintf(buf, sizeof(buf), "%s%s#a3b2cc %s#", d.sched, d.clock[0] ? "  " : "", d.clock);
    else snprintf(buf, sizeof(buf), "#a3b2cc %s#", d.clock[0] ? d.clock : "");
    for (int i = 0; i < NSCR; i++)
        if (m_hdrRight[i]) lv_label_set_text(m_hdrRight[i], buf);
    updateV2(d);

    // ---------------- home
    fmtGh(v, sizeof(v), d.hashGh, &unit);
    lv_label_set_text(m_hash, v);
    lv_obj_update_layout(m_hash);
    lv_obj_set_pos(m_hashUnit, 8 + lv_obj_get_width(m_hash) + 5, 38);
    lv_label_set_text(m_hashUnit, unit);
    float th = d.hashGh / 1000.0f;
    float jth = th > 0.01f ? d.powerW / th : 0;
    snprintf(buf, sizeof(buf), "%.0fW \xC2\xB7 %.1f J/TH \xC2\xB7 UP %s", d.powerW, jth, d.uptime);
    lv_label_set_text(m_homeSub, buf);

    int nOff = 0, nBkp = 0;
    for (int i = 0; i < d.nPools; i++) {
        if (d.pools[i].status == hc::ST_REDISTRIBUTED || d.pools[i].status == hc::ST_OFFLINE) nOff++;
        else if (d.pools[i].onBackup) nBkp++;
    }
    if (!d.hcActive) {
        snprintf(buf, sizeof(buf), d.nPools > 1 ? "STOCK DUAL POOL" : "SINGLE POOL");
    } else {
        int k = snprintf(buf, sizeof(buf), "%d POOL%s", d.nPools, d.nPools == 1 ? "" : "S");
        if (nOff) k += snprintf(buf + k, sizeof(buf) - k, " \xC2\xB7 %d REDIST", nOff);
        if (nBkp) snprintf(buf + k, sizeof(buf) - k, " \xC2\xB7 %d BKP", nBkp);
    }
    lv_label_set_text(m_splitTxt, buf);

    int eff[STRATUM_MAX_CONN], w[STRATUM_MAX_CONN];
    int n = d.nPools > STRATUM_MAX_CONN ? STRATUM_MAX_CONN : d.nPools;
    for (int i = 0; i < n; i++) eff[i] = d.pools[i].effPermille;
    hcSplitWidths(eff, n, SPLIT_W, w);
    int x = 0;
    for (int i = 0; i < STRATUM_MAX_CONN; i++) {
        if (i >= n || w[i] <= 0) {
            lv_obj_add_flag(m_seg[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        const HcLcdPool &p = d.pools[i];
        bool dead = p.status == hc::ST_REDISTRIBUTED || p.status == hc::ST_OFFLINE;
        lv_obj_clear_flag(m_seg[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(m_seg[i], x, 0);
        lv_obj_set_size(m_seg[i], w[i], SPLIT_H);
        lv_color_t col = lv_color_hex(SEG_COL[(p.pool - 1 + STRATUM_MAX_CONN) % STRATUM_MAX_CONN]);
        lv_obj_set_style_bg_color(m_seg[i], dead ? C_PANEL : col, 0);
        lv_obj_set_style_text_color(m_segLbl[i], dead ? C_RED : (p.pool == 3 || p.pool == 5 ? C_TEXT : C_NAVY), 0);
        double pct = p.effPermille / 10.0; // rc.2 (item 3): two decimals where the segment is wide enough
        if (dead) {
            if (w[i] >= 56) snprintf(buf, sizeof(buf), "P%d %s", p.pool, p.status == hc::ST_OFFLINE ? "OFFLINE" : "REDIST");
            else if (w[i] >= 38) snprintf(buf, sizeof(buf), "P%d OFF", p.pool);
            else snprintf(buf, sizeof(buf), "P%d", p.pool);
        } else {
            fmtGh(v, sizeof(v), p.gh, &unit);
            const char *bk = p.onBackup ? " BKP" : "";
            if (w[i] >= 120) snprintf(buf, sizeof(buf), "P%d %s %.2f%%%s", p.pool, v, pct, bk);
            else if (w[i] >= 84) snprintf(buf, sizeof(buf), "P%d %.2f%%%s", p.pool, pct, bk);
            else if (w[i] >= 64) snprintf(buf, sizeof(buf), "P%d %.2f%%", p.pool, pct);
            else if (w[i] >= 44) snprintf(buf, sizeof(buf), "P%d %d%%", p.pool, (int) (pct + 0.5));
            else snprintf(buf, sizeof(buf), "P%d", p.pool);
        }
        lv_label_set_text(m_segLbl[i], buf);
        x += w[i];
    }

    snprintf(buf, sizeof(buf), "#d3a049 ASIC# %.0f\xC2\xB0", d.asicT);
    lv_label_set_text(m_chip[0], buf);
    snprintf(buf, sizeof(buf), "#d3a049 VR# %.0f\xC2\xB0", d.vrT);
    lv_label_set_text(m_chip[1], buf);
    snprintf(buf, sizeof(buf), "#d3a049 BD# %s", d.bestAll[0] ? d.bestAll : "-");
    lv_label_set_text(m_chip[2], buf);
    snprintf(buf, sizeof(buf), "#f26a1b IP# %s", d.ip[0] ? d.ip : "-");
    lv_label_set_text(m_chip[3], buf);

    // ---------------- pools
    if (d.hcActive) {
        snprintf(buf, sizeof(buf), "#f26a1b %s#  %d MHz \xC2\xB7 %d mV \xC2\xB7 %d pool%s", d.sched[0] ? d.sched : "BASE SETTINGS",
                 d.freq, d.mv, d.nPools, d.nPools == 1 ? "" : "s");
    } else {
        snprintf(buf, sizeof(buf), "#f26a1b STOCK POOLS#  %d MHz \xC2\xB7 %d mV \xC2\xB7 multi-pool manager off", d.freq, d.mv);
    }
    lv_label_set_text(m_schedBar, buf);
    for (int i = 0; i < STRATUM_MAX_CONN; i++) {
        if (i >= n) {
            lv_obj_add_flag(m_row[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        const HcLcdPool &p = d.pools[i];
        lv_obj_clear_flag(m_row[i], LV_OBJ_FLAG_HIDDEN);
        snprintf(v, sizeof(v), "P%d", p.pool);
        lv_label_set_text(m_rowNr[i], v);
        double pct = p.effPermille / 10.0; // rc.2 (item 3): two decimals
        if (p.status == hc::ST_REDISTRIBUTED) snprintf(buf, sizeof(buf), "REDIST");
        else if (p.status == hc::ST_OFFLINE) snprintf(buf, sizeof(buf), "OFFLINE");
        else snprintf(buf, sizeof(buf), "%.2f%%", pct); // rc.2: "Backup" is in the status column (BKP did not fit with 2 decimals)
        lv_label_set_text(m_rowPct[i], buf);
        lv_obj_set_style_text_color(m_rowPct[i], p.status == hc::ST_REDISTRIBUTED || p.status == hc::ST_OFFLINE ? C_RED : C_GOLD, 0);
        lv_label_set_text(m_rowName[i], p.name[0] ? p.name : "-");
        fmtGh(v, sizeof(v), p.gh, &unit);
        snprintf(buf, sizeof(buf), "%s %s", v, unit[0] == 'T' ? "TH" : "GH");
        lv_label_set_text(m_rowGh[i], buf);
        lv_obj_set_style_bg_color(m_rowDot[i], statusColor(p.status), 0);
        lv_label_set_text(m_rowSt[i], statusShort(p.status));
        lv_obj_set_style_text_color(m_rowSt[i], statusColor(p.status), 0);
    }
    if (n > 0) lv_obj_add_flag(m_noPools, LV_OBJ_FLAG_HIDDEN);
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
    snprintf(buf, sizeof(buf), "#d3a049 EFFICIENCY# %.1f J/TH   #d3a049 HASHRATE# %s %s", jth, v, unit);
    lv_label_set_text(m_effLine, buf);
    snprintf(buf, sizeof(buf), "#d3a049 FAN# %d RPM \xC2\xB7 #d3a049 UP# %s \xC2\xB7 #d3a049 SHARES# %llu/%llu", d.fanRpm,
             d.uptime, (unsigned long long) d.accepted, (unsigned long long) d.rejected);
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


// ====================================================================== beta5: alert overlay
void hcDiffParts(double d, char *num, size_t numLen, char *unit, size_t unitLen)
{
    static const char *u[] = {"", "k", "M", "G", "T", "P", "E"};
    int i = 0;
    if (!(d > 0)) d = 0;
    while (d >= 1000.0 && i < 6) {
        d /= 1000.0;
        i++;
    }
    if (d >= 100.0) snprintf(num, numLen, "%.1f", d);
    else if (d >= 10.0) snprintf(num, numLen, "%.1f", d); // same precision as the web toast
    else snprintf(num, numLen, "%.2f", d);
    // "101.0" -> "101" like the mockup for 3-digit values
    size_t n = strlen(num);
    if (d >= 100.0 && n > 2 && num[n - 1] == '0' && num[n - 2] == '.') num[n - 2] = 0;
    snprintf(unit, unitLen, "%s", u[i]);
}

// keep long pool / worker names inside the 296 px line (fonts have no ellipsis glyph)
static const char *shortName(const char *s, const char *dflt, char *out, size_t len, size_t maxc)
{
    if (!s || !s[0]) return dflt;
    size_t n = strlen(s);
    if (n <= maxc) return s;
    snprintf(out, len, "%.*s..", (int) (maxc - 2), s);
    return out;
}

static void fmtUp(uint32_t s, char *out, size_t len)
{
    uint32_t d = s / 86400, h = (s % 86400) / 3600, m = (s % 3600) / 60;
    if (d) snprintf(out, len, "%lud %luh %lum", (unsigned long) d, (unsigned long) h, (unsigned long) m);
    else if (h) snprintf(out, len, "%luh %lum", (unsigned long) h, (unsigned long) m);
    else snprintf(out, len, "%lum", (unsigned long) m);
}

// big number + small unit, centred on x (relative to parent centre)
static bool bigValue(lv_obj_t *p, int cx, int y, double v, lv_color_t numCol, lv_color_t unitCol)
{
    char num[16], unit[4];
    hcDiffParts(v, num, sizeof(num), unit, sizeof(unit));
    lv_obj_t *row = lv_obj_create(p);
    if (!row) return false;
    plain(row);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(row, 3, 0);
    lv_obj_t *a = label(row, &hc_font_orb36, numCol, 0, 0, num);
    lv_obj_t *b = label(row, &hc_font_raj16, unitCol, 0, 0, unit);
    if (!a || !b) return false;
    lv_obj_set_style_pad_bottom(b, 4, 0);
    lv_obj_align(row, LV_ALIGN_TOP_MID, cx, y);
    return true;
}

static lv_obj_t *centred(lv_obj_t *p, const lv_font_t *f, lv_color_t c, int y, const char *txt, int w = 296)
{
    // one line, fixed size: long mode + recolor are set before the text so LVGL measures the
    // final text against the final box (setting DOT on a not yet laid out label truncated
    // everything to "..." in the host render)
    lv_obj_t *l = lv_label_create(p);
    if (!l) return nullptr;
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_recolor(l, true);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_size(l, w, lv_font_get_line_height(f));
    lv_label_set_text(l, txt);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    return l;
}

void HcScreens::hideAlert()
{
    if (m_alert) {
        lv_obj_del(m_alert);
        m_alert = nullptr;
    }
}

bool HcScreens::showAlert(const hc::AlertLcd &a, const char *headerRight)
{
    hideAlert();
    lv_obj_t *o = lv_obj_create(lv_layer_top());
    if (!o) return false;
    m_alert = o;
    plain(o);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_size(o, 320, 170);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_bg_color(o, C_NAVY, 0);
    lv_obj_set_style_bg_grad_color(o, C_NAVY_DEEP, 0);
    lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);

    lv_obj_t *brand = label(o, &hc_font_raj13, C_TEXT, 5, 1, "hcuk#f26a1b OS#");
    if (!brand) { hideAlert(); return false; }
    lv_label_set_recolor(brand, true);
    label(o, &hc_font_raj13, C_DIM, 52, 1, "ALERT");
    lv_obj_t *hr = label(o, &hc_font_raj13, C_GOLD, 0, 1, headerRight ? headerRight : a.clock);
    if (hr) {
        lv_obj_set_width(hr, 200);
        lv_obj_set_style_text_align(hr, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(hr, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(hr, 320 - 5 - 200, 1);
    }
    bool block = a.type == hc::ALERT_POSSIBLE_BLOCK;
    lv_obj_t *p = panel(o, 4, 18, 312, 148, block ? C_ORANGE : C_GOLD);
    if (!p) { hideAlert(); return false; }

    char line[160], up[24];
    bool ok = true;
    if (block) {
        ok &= centred(p, &hc_font_orb20, C_ORANGE, 2, "POSSIBLE BLOCK!") != nullptr;
        ok &= bigValue(p, -76, 34, a.diff, C_TEXT, C_ORANGE);
        ok &= label(p, &hc_font_orb20, C_GOLD, 146, 42, ">") != nullptr;
        ok &= bigValue(p, 76, 34, a.other, C_TEXT, C_ORANGE);
        lv_obj_t *l1 = label(p, &hc_font_raj13, C_ORANGE, 0, 70, "SHARE");
        lv_obj_t *l2 = label(p, &hc_font_raj13, C_ORANGE, 0, 70, "NETWORK");
        if (l1) lv_obj_align(l1, LV_ALIGN_TOP_MID, -76, 72);
        if (l2) lv_obj_align(l2, LV_ALIGN_TOP_MID, 76, 72);
        char sp[24], sw[24];
        snprintf(line, sizeof(line), "%s #5a6b8c \xC2\xB7# #d3a049 %s# #5a6b8c \xC2\xB7# %s #5a6b8c \xC2\xB7# %s", a.coin,
                 shortName(a.pool, "pool", sp, sizeof(sp), 12), shortName(a.worker, "default", sw, sizeof(sw), 12), a.clock);
        ok &= centred(p, &hc_font_raj16, C_TEXT, 92, line) != nullptr;
        lv_obj_t *b = lv_obj_create(p);
        if (b) {
            plain(b);
            lv_obj_set_size(b, 296, 26);
            lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 116);
            lv_obj_set_style_radius(b, 6, 0);
            lv_obj_set_style_bg_color(b, C_NAVY_DEEP, 0);
            lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
            lv_obj_set_style_border_color(b, C_LINE, 0);
            lv_obj_set_style_border_width(b, 1, 0);
            lv_obj_t *t = label(b, &hc_font_raj16, C_GOLD, 0, 0, "check pool to confirm");
            if (t) lv_obj_center(t);
        }
    } else if (a.type == hc::ALERT_TEST) {
        ok &= centred(p, &hc_font_orb20, C_GOLD, 8, "TEST ALERT") != nullptr;
        ok &= centred(p, &hc_font_raj16, C_TEXT, 46, "LCD alerts are working") != nullptr;
        ok &= centred(p, &hc_font_raj16, C_MUTED, 72, "press a button to close") != nullptr;
        snprintf(line, sizeof(line), "%s", a.clock);
        ok &= centred(p, &hc_font_raj16, C_GOLD, 100, line) != nullptr;
    } else {
        ok &= centred(p, &hc_font_orb20, C_GOLD, 2, "NEW BEST") != nullptr;
        lv_obj_t *pill = label(p, &hc_font_raj13, C_ORANGE, 0, 30, a.type == hc::ALERT_BEST_ALL ? "ALL TIME" : "24 HOURS");
        if (pill) {
            lv_obj_set_style_bg_color(pill, lv_color_hex(0x3A1F10), 0);
            lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
            lv_obj_set_style_border_color(pill, C_ORANGE, 0);
            lv_obj_set_style_border_width(pill, 1, 0);
            lv_obj_set_style_radius(pill, 8, 0);
            lv_obj_set_style_pad_hor(pill, 8, 0);
            lv_obj_set_style_pad_ver(pill, 1, 0);
            lv_obj_align(pill, LV_ALIGN_TOP_MID, 0, 27);
        }
        ok &= bigValue(p, 0, 52, a.diff, C_TEXT, C_GOLD);
        char pn[16], pu[4];
        hcDiffParts(a.other, pn, sizeof(pn), pu, sizeof(pu));
        snprintf(line, sizeof(line), "prev  %s %s", pn, pu);
        ok &= centred(p, &hc_font_raj16, C_MUTED, 88, line) != nullptr;
        char sp[24], sw[24];
        snprintf(line, sizeof(line), "%s #5a6b8c \xC2\xB7# #d3a049 %s#", shortName(a.worker, "default", sw, sizeof(sw), 16),
                 shortName(a.pool, "pool", sp, sizeof(sp), 16));
        ok &= centred(p, &hc_font_raj16, C_TEXT, 108, line) != nullptr;
        fmtUp(a.uptimeS, up, sizeof(up));
        snprintf(line, sizeof(line), "uptime  %s", up);
        ok &= centred(p, &hc_font_raj16, C_GOLD, 128, line) != nullptr;
    }
    if (!ok) {
        hideAlert();
        return false;
    }
    applyTheme(s_themeName, s_followTheme); // rc2: new alert overlay follows the current LCD theme
    return true;
}

// ====================================================================== v2 screens
void hcPriceText(double p, char *buf, size_t len)
{
    if (!(p > 0)) { snprintf(buf, len, "--"); return; }
    if (p >= 100000) snprintf(buf, len, "%.0f", p);
    else if (p >= 1000) snprintf(buf, len, "%.0f", p);
    else if (p >= 1) snprintf(buf, len, "%.2f", p);
    else if (p >= 0.01) snprintf(buf, len, "%.4f", p);
    else snprintf(buf, len, "%.5f", p);
}

int hcFitZoom(int w, int h, int maxW, int maxH)
{
    if (w <= 0 || h <= 0) return 256;
    int zw = maxW * 256 / w, zh = maxH * 256 / h;
    int z = zw < zh ? zw : zh;
    if (z > 512) z = 512;
    if (z < 64) z = 64;
    return z;
}

static lv_obj_t *titled(lv_obj_t *parent, int x, int y, int w, int h, lv_color_t border, const char *title, bool accent)
{
    lv_obj_t *p = panel(parent, x, y, w, h, border, accent);
    if (!p) return nullptr;
    if (!label(p, &hc_font_raj13, C_GOLD, 8, 3, title)) return nullptr;
    return p;
}

bool HcScreens::initV2()
{
    // ------------------------------------------------------------------ stats
    NN(stats = screen(4, "STATS"));
    lv_obj_t *a = titled(stats, 4, 18, 312, 60, C_ORANGE, "HASHRATE", true);
    NN(a);
    // rc.2 (item 1): the miner's IP on the hcukOS stats screen (the default screen), right of the title
    NN(m_sIp = label(a, &ui_font_OpenSansBold14, C_TEXT, 0, 2, "")); // rc.3 (item 10) / rc.4 (item 2): bigger, bold
    lv_label_set_recolor(m_sIp, true);
    lv_obj_set_width(m_sIp, 200);
    lv_obj_set_style_text_align(m_sIp, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(m_sIp, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(m_sIp, 312 - 8 - 200, 2);
    NN(m_sHash = label(a, &hc_font_orb36, C_TEXT, 8, 17, "--"));
    NN(m_sHashUnit = label(a, &hc_font_raj16, C_GOLD, 0, 33, "TH/s"));
    lv_obj_t *b = titled(stats, 4, 81, 154, 42, C_GOLD, "SESSION BEST", false);
    NN(b);
    NN(m_sSess = label(b, &hc_font_orb20, C_TEXT, 8, 17, "--"));
    lv_obj_t *c = titled(stats, 162, 81, 154, 42, C_GOLD, "ALL-TIME BEST", false);
    NN(c);
    NN(m_sAll = label(c, &hc_font_orb20, C_GOLD_HI, 8, 17, "--"));
    lv_obj_t *t1 = titled(stats, 4, 126, 100, 42, C_ORANGE, "ASIC \xC2\xB0" "C", false);
    NN(t1);
    NN(m_sAsic = label(t1, &hc_font_orb20, C_TEXT, 8, 17, "--"));
    lv_obj_t *t2 = titled(stats, 110, 126, 100, 42, C_GOLD, "VR \xC2\xB0" "C", false);
    NN(t2);
    NN(m_sVr = label(t2, &hc_font_orb20, C_TEXT, 8, 17, "--"));
    lv_obj_t *t3 = titled(stats, 216, 126, 100, 42, C_GOLD, "FAN %", false);
    NN(t3);
    NN(m_sFan = label(t3, &hc_font_orb20, C_TEXT, 8, 17, "--"));
    NN(m_sRpm = label(t3, &hc_font_raj13, C_MUTED, 0, 3, ""));
    lv_obj_set_width(m_sRpm, 60);
    lv_obj_set_style_text_align(m_sRpm, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(m_sRpm, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(m_sRpm, 100 - 6 - 60, 3);

    // ------------------------------------------------------------------ coin price + block height
    NN(price = screen(5, "PRICE"));
    lv_obj_t *p1 = panel(price, 4, 18, 312, 82, C_ORANGE);
    NN(p1);
    m_pP1 = p1;
    NN(m_pTitle = label(p1, &hc_font_raj13, C_GOLD, 8, 3, "PRICE"));
    NN(m_pVal = label(p1, &hc_font_orb36, C_TEXT, 8, 20, "--"));
    NN(m_pUnit = label(p1, &hc_font_raj16, C_GOLD, 0, 36, ""));
    NN(m_pSub = label(p1, &hc_font_raj13, C_MUTED, 8, 62, ""));
    lv_obj_set_width(m_pSub, 296);
    lv_label_set_long_mode(m_pSub, LV_LABEL_LONG_DOT);
    lv_obj_t *p2 = titled(price, 4, 104, 312, 62, C_GOLD, "BLOCK HEIGHT", false);
    NN(p2);
    m_pP2 = p2;
    NN(m_pHeight = label(p2, &hc_font_orb36, C_TEXT, 8, 17, "--"));
    NN(m_pHSub = label(p2, &hc_font_raj13, C_MUTED, 0, 3, ""));
    lv_obj_set_width(m_pHSub, 190);
    lv_obj_set_style_text_align(m_pHSub, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(m_pHSub, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(m_pHSub, 312 - 8 - 190, 3);
    // multi-coin rows (hidden unless two or more coins are being mined)
    NN(m_pPage = label(price, &hc_font_raj13, C_MUTED, 98, 1, ""));
    for (int k = 0; k < 3; k++) {
        lv_obj_t *r = panel(price, 4, 18 + k * 50, 312, 47, k == 0 ? C_ORANGE : C_GOLD);
        NN(r);
        m_pRow[k] = r;
        NN(m_pRTick[k] = label(r, &hc_font_orb20, C_ORANGE, 8, 3, "--"));
        NN(m_pRPrice[k] = label(r, &hc_font_orb20, C_TEXT, 66, 3, "--"));
        NN(m_pRCur[k] = label(r, &hc_font_raj13, C_GOLD, 0, 9, ""));
        NN(m_pRShare[k] = label(r, &hc_font_raj16, C_GOLD, 0, 2, ""));
        lv_obj_set_width(m_pRShare[k], 90);
        lv_obj_set_style_text_align(m_pRShare[k], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(m_pRShare[k], 312 - 8 - 90, 2);
        NN(m_pRSub[k] = label(r, &hc_font_raj13, C_MUTED, 8, 27, ""));
        lv_obj_set_width(m_pRSub[k], 190);
        lv_label_set_long_mode(m_pRSub[k], LV_LABEL_LONG_DOT);
        NN(m_pRH[k] = label(r, &hc_font_raj13, C_MUTED, 0, 27, ""));
        lv_obj_set_width(m_pRH[k], 112);
        lv_obj_set_style_text_align(m_pRH[k], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(m_pRH[k], 312 - 8 - 112, 27);
        lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
    }

    // ------------------------------------------------------------------ big logo + hashrate
    logoHr = lv_obj_create(NULL);
    NN(logoHr);
    plain(logoHr);
    lv_obj_set_style_bg_color(logoHr, C_NAVY, 0);
    lv_obj_set_style_bg_grad_color(logoHr, C_NAVY_DEEP, 0);
    lv_obj_set_style_bg_grad_dir(logoHr, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(logoHr, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(logoHr, 0, 0);
    NN(m_lImg = lv_img_create(logoHr));
    setBigLogo(m_defLogo ? m_defLogo : &hc_img_logo);
    lv_obj_t *hb = lv_obj_create(logoHr);
    NN(hb);
    plain(hb);
    lv_obj_set_size(hb, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(hb, C_NAVY_DEEP, 0);
    lv_obj_set_style_bg_opa(hb, LV_OPA_80, 0);
    lv_obj_set_style_border_color(hb, C_ORANGE, 0);
    lv_obj_set_style_border_width(hb, 1, 0);
    lv_obj_set_style_radius(hb, 8, 0);
    lv_obj_set_style_pad_hor(hb, 10, 0);
    lv_obj_set_style_pad_ver(hb, 2, 0);
    lv_obj_set_flex_flow(hb, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hb, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(hb, 5, 0);
    NN(m_lHash = label(hb, &hc_font_orb36, C_TEXT, 0, 0, "--"));
    NN(m_lUnit = label(hb, &hc_font_raj16, C_GOLD, 0, 0, "TH/s"));
    lv_obj_set_style_pad_bottom(m_lUnit, 6, 0);
    lv_obj_align(hb, LV_ALIGN_BOTTOM_MID, 0, -4);

    // ------------------------------------------------------------------ pool QR link
    NN(qr = screen(6, "POOL LINK"));
    NN(m_qrTxt = label(qr, &hc_font_raj13, C_TEXT, 8, 24, ""));
    lv_obj_set_width(m_qrTxt, 150);
    lv_label_set_long_mode(m_qrTxt, LV_LABEL_LONG_WRAP);
    lv_obj_t *hint = label(qr, &hc_font_raj13, C_MUTED, 8, 150, "scan with your phone");
    NN(hint);
    return true;
}

bool HcScreens::setQr(const char *url)
{
    m_qrOk = false;
    if (!qr || !m_qrTxt) return false;
    if (m_qrCanvas) { lv_obj_del(m_qrCanvas); m_qrCanvas = nullptr; }
    if (m_qrBuf) { lv_mem_free(m_qrBuf); m_qrBuf = nullptr; }
    lv_label_set_text(m_qrTxt, url ? url : "");
    if (!url || !url[0]) return false;
    const int maxVer = 10; // 200 characters fit at ECC LOW
    uint8_t *tmp = (uint8_t *) lv_mem_alloc(qrcodegen_BUFFER_LEN_FOR_VERSION(maxVer));
    uint8_t *code = (uint8_t *) lv_mem_alloc(qrcodegen_BUFFER_LEN_FOR_VERSION(maxVer));
    bool ok = tmp && code &&
              qrcodegen_encodeText(url, tmp, code, qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN, maxVer, qrcodegen_Mask_AUTO, true);
    if (tmp) lv_mem_free(tmp);
    if (!ok) {
        if (code) lv_mem_free(code);
        lv_label_set_text(m_qrTxt, "link too long for a QR code");
        return false;
    }
    int n = qrcodegen_getSize(code);
    const int quiet = 2;
    int scale = 148 / (n + 2 * quiet);
    if (scale < 1) scale = 1;
    int img = (n + 2 * quiet) * scale;
    m_qrBuf = (lv_color_t *) lv_mem_alloc((size_t) img * img * sizeof(lv_color_t));
    if (!m_qrBuf) { lv_mem_free(code); return false; }
    for (int i = 0; i < img * img; i++) m_qrBuf[i] = lv_color_white();
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            if (!qrcodegen_getModule(code, x, y)) continue;
            for (int dy = 0; dy < scale; dy++)
                for (int dx = 0; dx < scale; dx++)
                    m_qrBuf[((quiet + y) * scale + dy) * img + (quiet + x) * scale + dx] = lv_color_black();
        }
    lv_mem_free(code);
    m_qrCanvas = lv_canvas_create(qr);
    if (!m_qrCanvas) { lv_mem_free(m_qrBuf); m_qrBuf = nullptr; return false; }
    lv_canvas_set_buffer(m_qrCanvas, m_qrBuf, img, img, LV_IMG_CF_TRUE_COLOR);
    lv_obj_align(m_qrCanvas, LV_ALIGN_RIGHT_MID, -8, 8);
    m_qrOk = true;
    return true;
}

void HcScreens::setBigLogo(const lv_img_dsc_t *src)
{
    if (!m_lImg || !src) return;
    lv_img_set_src(m_lImg, src);
    // the hashrate box covers the bottom ~46 px: fit the logo above it
    lv_img_set_zoom(m_lImg, (uint16_t) hcFitZoom(src->header.w, src->header.h, 300, 116));
    lv_img_set_antialias(m_lImg, true);
    // zoom scales around the image centre (the object keeps its unzoomed size): centre it at y = 64
    lv_obj_align(m_lImg, LV_ALIGN_TOP_MID, 0, 64 - (int) src->header.h / 2);
    lv_obj_invalidate(m_lImg);
}

void HcScreens::updateV2(const HcLcdData &d)
{
    if (!stats || !price || !logoHr) return;
    char buf[96];
    char v[24];
    const char *unit = "";
    // stats
    fmtGh(v, sizeof(v), d.hashGh, &unit);
    lv_label_set_text(m_sHash, v);
    lv_obj_update_layout(m_sHash);
    lv_obj_set_pos(m_sHashUnit, 8 + lv_obj_get_width(m_sHash) + 5, 33);
    lv_label_set_text(m_sHashUnit, unit);
    snprintf(buf, sizeof(buf), "#f26a1b IP# %s", d.ip[0] ? d.ip : "-");
    lv_label_set_text(m_sIp, buf);
    lv_label_set_text(m_sSess, d.bestSession[0] ? d.bestSession : "--");
    if (d.best.diff[4] > 0) {
        suffixString((uint64_t) d.best.diff[4], v, sizeof(v), 3);
        lv_label_set_text(m_sAll, v);
    } else {
        lv_label_set_text(m_sAll, "--");
    }
    snprintf(v, sizeof(v), "%.1f", d.asicT);
    lv_label_set_text(m_sAsic, v);
    snprintf(v, sizeof(v), "%.1f", d.vrT);
    lv_label_set_text(m_sVr, v);
    snprintf(v, sizeof(v), "%d", d.fanPct);
    lv_label_set_text(m_sFan, v);
    snprintf(v, sizeof(v), "%d rpm", d.fanRpm);
    lv_label_set_text(m_sRpm, v);

    // price + height: one coin = the big single layout, two or more = rows (3 per page)
    {
        int n = d.nCoins < 0 ? 0 : (d.nCoins > hc::V2_COINS_MAX ? hc::V2_COINS_MAX : d.nCoins);
        m_pricePages = hc::coinPageCount(n);
        if (m_pricePage >= m_pricePages) m_pricePage = m_pricePages - 1;
        if (m_pricePage < 0) m_pricePage = 0;
        bool multi = n >= 2;
        for (lv_obj_t *o : {m_pP1, m_pP2}) {
            if (multi) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
        }
        if (!multi) {
            for (int k = 0; k < 3; k++) lv_obj_add_flag(m_pRow[k], LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(m_pPage, "");
            hc::V2Coin c{};
            if (n >= 1) c = d.coins[0];
            bool known = c.ticker[0] && strcmp(c.ticker, "?") && strcmp(c.ticker, "Auto");
            bool ok = known && c.state == hc::PS_OK && c.price > 0;
            snprintf(buf, sizeof(buf), "%s PRICE", known ? c.ticker : "COIN");
            lv_label_set_text(m_pTitle, buf);
            hcPriceText(ok ? c.price : 0, v, sizeof(v));
            lv_label_set_text(m_pVal, v);
            lv_obj_update_layout(m_pVal);
            lv_obj_set_pos(m_pUnit, 8 + lv_obj_get_width(m_pVal) + 6, 36);
            lv_label_set_text(m_pUnit, ok ? c.currency : "");
            if (!known) snprintf(buf, sizeof(buf), "coin not detected yet");
            else if (ok) {
                if (c.ageS < 120) snprintf(buf, sizeof(buf), "%s spot \xC2\xB7 just now", c.source);
                else snprintf(buf, sizeof(buf), "%s spot \xC2\xB7 %u min ago", c.source, (unsigned) (c.ageS / 60));
            } else {
                hc::priceStateText(c.state, c.ticker, c.source, buf, sizeof(buf));
            }
            lv_label_set_text(m_pSub, buf);
            if (c.height) snprintf(v, sizeof(v), "%u", (unsigned) c.height);
            else snprintf(v, sizeof(v), "--");
            lv_label_set_text(m_pHeight, v);
            snprintf(buf, sizeof(buf), "%s%sfrom the pool job", known ? c.ticker : "", known ? " \xC2\xB7 " : "");
            lv_label_set_text(m_pHSub, buf);
        } else {
            int first = 0, cnt = 0;
            hc::coinPageRange(n, m_pricePage, &first, &cnt);
            if (m_pricePages > 1) snprintf(buf, sizeof(buf), "%d/%d", m_pricePage + 1, m_pricePages);
            else snprintf(buf, sizeof(buf), "%d coins", n);
            lv_label_set_text(m_pPage, buf);
            for (int k = 0; k < 3; k++) {
                if (k >= cnt) { lv_obj_add_flag(m_pRow[k], LV_OBJ_FLAG_HIDDEN); continue; }
                const hc::V2Coin &c = d.coins[first + k];
                lv_obj_clear_flag(m_pRow[k], LV_OBJ_FLAG_HIDDEN);
                bool ok = c.state == hc::PS_OK && c.price > 0;
                lv_label_set_text(m_pRTick[k], c.ticker);
                hcPriceText(ok ? c.price : 0, v, sizeof(v));
                lv_label_set_text(m_pRPrice[k], v);
                lv_obj_update_layout(m_pRPrice[k]);
                lv_obj_set_pos(m_pRCur[k], 66 + lv_obj_get_width(m_pRPrice[k]) + 5, 9);
                lv_label_set_text(m_pRCur[k], ok ? c.currency : "");
                snprintf(buf, sizeof(buf), "%.2f%%", c.sharePermille / 10.0);
                lv_label_set_text(m_pRShare[k], buf);
                if (ok) {
                    if (c.ageS < 120) snprintf(buf, sizeof(buf), "%s \xC2\xB7 just now", c.source);
                    else snprintf(buf, sizeof(buf), "%s \xC2\xB7 %u min ago", c.source, (unsigned) (c.ageS / 60));
                } else if (c.state == hc::PS_NONE) {
                    snprintf(buf, sizeof(buf), "no price (Coinbase, CoinGecko)"); // short: shares the row with the height
                } else {
                    hc::priceStateText(c.state, c.ticker, c.source, buf, sizeof(buf));
                }
                lv_label_set_text(m_pRSub[k], buf);
                if (c.height) snprintf(buf, sizeof(buf), "height %u", (unsigned) c.height);
                else snprintf(buf, sizeof(buf), "height --");
                lv_label_set_text(m_pRH[k], buf);
            }
        }
    }

    // logo + hashrate
    fmtGh(v, sizeof(v), d.hashGh, &unit);
    lv_label_set_text(m_lHash, v);
    lv_label_set_text(m_lUnit, unit);
}

void HcScreens::setPricePage(int page, const HcLcdData &d)
{
    m_pricePage = page;
    updateV2(d);
}

void HcScreens::setPaused(bool paused, const char *info)
{
    if (!paused) {
        if (m_paused) {
            lv_obj_del(m_paused);
            m_paused = nullptr;
            m_pausedTxt = nullptr;
        }
        return;
    }
    if (!m_paused) {
        m_paused = lv_obj_create(lv_layer_top());
        if (!m_paused) return;
        plain(m_paused);
        lv_obj_set_size(m_paused, 312, 40);
        lv_obj_align(m_paused, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_radius(m_paused, 8, 0);
        lv_obj_set_style_bg_color(m_paused, C_NAVY_DEEP, 0);
        lv_obj_set_style_bg_opa(m_paused, LV_OPA_90, 0);
        lv_obj_set_style_border_color(m_paused, C_ORANGE, 0);
        lv_obj_set_style_border_width(m_paused, 2, 0);
        m_pausedTxt = label(m_paused, &hc_font_raj16, C_TEXT, 0, 0, "");
        if (!m_pausedTxt) return;
        lv_label_set_recolor(m_pausedTxt, true);
        lv_obj_set_width(m_pausedTxt, 300);
        lv_obj_set_style_text_align(m_pausedTxt, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(m_pausedTxt, LV_LABEL_LONG_DOT);
        lv_obj_align(m_pausedTxt, LV_ALIGN_CENTER, 0, 0);
    }
    char buf[80];
    snprintf(buf, sizeof(buf), "#f26a1b HASHING PAUSED#  %s", info ? info : "");
    if (m_pausedTxt) lv_label_set_text(m_pausedTxt, buf);
    applyTheme(s_themeName, s_followTheme); // rc2: paused banner follows the current LCD theme
}


// v2.1: optional LCD theme sync (default off = Classic hcukOS colours)
// rc2: objects are recognised by their *role* (root screen, panel, chip, corner tick, bar, deep-navy box),
// never by their current colour, so switching between themes (and back to Classic) always works.
// lv_obj_get_width/height return 0 on screens that are not the active one, so sizes come from the style.
struct HcThemePal { lv_color_t bg, bgDeep, panel, panel2, accent, accent2, barBg; };

static bool sameColor(lv_color_t a, lv_color_t b) { return a.full == b.full; }

static bool isTick(lv_obj_t *o)
{
    return lv_obj_get_style_width(o, LV_PART_MAIN) == 8 && lv_obj_get_style_height(o, LV_PART_MAIN) == 2
        && lv_obj_get_style_border_width(o, LV_PART_MAIN) == 0;
}

static void restyleTree(lv_obj_t *obj, const HcThemePal &t, bool alertRoot)
{
    if (!obj) return;
    const bool root = lv_obj_get_parent(obj) == nullptr || alertRoot;
    const lv_coord_t bw = lv_obj_get_style_border_width(obj, LV_PART_MAIN);
    const lv_coord_t rad = lv_obj_get_style_radius(obj, LV_PART_MAIN);
    if (root) {
        // screen background (gradient top -> deep bottom, as in Classic)
        lv_obj_set_style_bg_color(obj, t.bg, LV_PART_MAIN);
        lv_obj_set_style_bg_grad_color(obj, t.bgDeep, LV_PART_MAIN);
    } else if (bw == 1 && (rad == 6 || rad == 9)) {
        // panels (radius 6) and chips (radius 9)
        lv_obj_set_style_bg_color(obj, t.panel, LV_PART_MAIN);
        lv_obj_set_style_bg_grad_color(obj, t.panel2, LV_PART_MAIN);
        // keep green/red status borders and the orange alert borders intact; restyle navy/gold borders
        lv_color_t curBdr = lv_obj_get_style_border_color(obj, LV_PART_MAIN);
        if (!sameColor(curBdr, C_GREEN) && !sameColor(curBdr, C_RED) && !sameColor(curBdr, C_ORANGE)) {
            lv_obj_set_style_border_color(obj, t.accent2, LV_PART_MAIN);
        }
    } else if (isTick(obj)) {
        // corner ticks on panels
        lv_obj_set_style_bg_color(obj, t.accent, LV_PART_MAIN);
    } else if (lv_obj_check_type(obj, &lv_bar_class)) {
        lv_obj_set_style_bg_color(obj, t.barBg, LV_PART_MAIN);
    } else if (bw == 1 && rad == 8 && lv_obj_get_style_bg_opa(obj, LV_PART_MAIN) != LV_OPA_TRANSP) {
        // deep-navy boxes (hashrate box on the big-logo screen)
        lv_obj_set_style_bg_color(obj, t.bgDeep, LV_PART_MAIN);
    }
    uint32_t cnt = lv_obj_get_child_cnt(obj);
    for (uint32_t i = 0; i < cnt; i++) {
        restyleTree(lv_obj_get_child(obj, i), t, false);
    }
}

void HcScreens::applyTheme(const char *themeName, bool followWebTheme)
{
    HcThemePal t = {C_NAVY, C_NAVY_DEEP, C_PANEL, C_PANEL2, C_ORANGE, C_GOLD, C_BAR_BG};
    if (followWebTheme && themeName && themeName[0]) {
        if (!strcmp(themeName, "hcukos-dark")) {
            t = {lv_color_hex(0x070A10), lv_color_hex(0x04060A), lv_color_hex(0x101622), lv_color_hex(0x0B0F18),
                 lv_color_hex(0xF26A1B), lv_color_hex(0xD98A2B), lv_color_hex(0x05070C)};
        } else if (!strcmp(themeName, "hcukos-cyber")) {
            t = {lv_color_hex(0x080414), lv_color_hex(0x04020A), lv_color_hex(0x130A26), lv_color_hex(0x0D071B),
                 lv_color_hex(0x00F0FF), lv_color_hex(0xFF2A85), lv_color_hex(0x05020C)};
        } else if (!strcmp(themeName, "dark") || !strcmp(themeName, "gaia-dark")) {
            t = {lv_color_hex(0x0D1117), lv_color_hex(0x080B0F), lv_color_hex(0x161B22), lv_color_hex(0x11151C),
                 lv_color_hex(0x2F81F7), lv_color_hex(0x58A6FF), lv_color_hex(0x090C10)};
        } else if (!strcmp(themeName, "cosmic")) {
            t = {lv_color_hex(0x1B1B38), lv_color_hex(0x12122A), lv_color_hex(0x252547), lv_color_hex(0x1F1F3D),
                 lv_color_hex(0xA16EFF), lv_color_hex(0x00D68F), lv_color_hex(0x14142C)};
        }
        // "hcukos" (Classic) and the light themes keep the Classic hcukOS colours
    }
    lv_obj_t *all[] = {home, pools, temps, best, stats, price, logoHr, qr, splash};
    for (lv_obj_t *s : all) restyleTree(s, t, false);
    if (m_alert) restyleTree(m_alert, t, true);
    if (m_paused) restyleTree(m_paused, t, true);
    snprintf(s_themeName, sizeof(s_themeName), "%s", themeName ? themeName : "hcukos");
    s_followTheme = followWebTheme;
}
