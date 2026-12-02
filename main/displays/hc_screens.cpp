// hcukOS beta4 - branded LCD screens (320x170), see hc_screens.h
// SPDX-License-Identifier: GPL-3.0-or-later
#include "hc_screens.h"

#include <stdio.h>
#include <string.h>

#include "../hashchaser/hc_core.h"
#include "../utils.h"

// palette sampled from hashchaseruk-banner.jpg (same values as the web theme)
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
        lv_obj_set_width(m_rowName[i], 100);
        lv_label_set_long_mode(m_rowName[i], LV_LABEL_LONG_DOT);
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
    return true;
}

void HcScreens::setLogo(const lv_img_dsc_t *thumb)
{
    const lv_img_dsc_t *src = thumb ? thumb : &hc_img_logo;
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
        int pct = (p.effPermille + 5) / 10;
        if (dead) {
            if (w[i] >= 56) snprintf(buf, sizeof(buf), "P%d %s", p.pool, p.status == hc::ST_OFFLINE ? "OFFLINE" : "REDIST");
            else if (w[i] >= 38) snprintf(buf, sizeof(buf), "P%d OFF", p.pool);
            else snprintf(buf, sizeof(buf), "P%d", p.pool);
        } else {
            fmtGh(v, sizeof(v), p.gh, &unit);
            const char *bk = p.onBackup ? " BKP" : "";
            if (w[i] >= 100) snprintf(buf, sizeof(buf), "P%d %s %d%%%s", p.pool, v, pct, bk);
            else if (w[i] >= 70) snprintf(buf, sizeof(buf), "P%d %d%%%s", p.pool, pct, bk);
            else if (w[i] >= 44) snprintf(buf, sizeof(buf), "P%d %d%%", p.pool, pct);
            else snprintf(buf, sizeof(buf), "P%d", p.pool);
        }
        lv_label_set_text(m_segLbl[i], buf);
        x += w[i];
    }

    snprintf(buf, sizeof(buf), "#d3a049 ASIC# %.0f\xC2\xB0", d.asicT);
    lv_label_set_text(m_chip[0], buf);
    snprintf(buf, sizeof(buf), "#d3a049 VR# %.0f\xC2\xB0", d.vrT);
    lv_label_set_text(m_chip[1], buf);
    snprintf(buf, sizeof(buf), "#d3a049 BD# %s", d.bestSession[0] ? d.bestSession : "-");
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
        int pct = (p.effPermille + 5) / 10;
        if (p.status == hc::ST_REDISTRIBUTED) snprintf(buf, sizeof(buf), "REDIST");
        else if (p.status == hc::ST_OFFLINE) snprintf(buf, sizeof(buf), "OFFLINE");
        else snprintf(buf, sizeof(buf), p.onBackup ? "%d%% BKP" : "%d%%", pct);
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
