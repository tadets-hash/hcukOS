// builds the settings document the way the firmware does (same key names as hc_config.cpp / nvs_config.h)
#pragma once
#include <string>
#include <stdio.h>
#include "ArduinoJson.h"
#include "hc_core.h"
#include "hc_profile.h"

namespace gen {

inline std::string str(unsigned seed, int n)   // printable, high-entropy-ish text of exactly n chars
{
    static const char a[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::string s;
    unsigned x = seed * 2654435761u + 12345u;
    for (int i = 0; i < n; i++) { x = x * 1664525u + 1013904223u; s += a[(x >> 24) % (sizeof(a) - 1)]; }
    return s;
}

// maxLen: every pool/backup field at its maximum (url 127, user 127, pass 63, name 24), else realistic values
inline void build(JsonDocument &d, bool maxLen, unsigned salt = 0)
{
    // stock keys (Wi-Fi, stock pool 1/2, fan, influx, discord, OTP ...)
    d["wifissid"] = str(1, 32); d["wifipass"] = str(2, 63); d["hostname"] = "Tabit";
    d["stratumurl"] = maxLen ? str(3 + salt, 127) : "solo.fenixpool.io"; d["stratumport"] = 3333;
    d["stratumuser"] = maxLen ? str(4, 127) : str(4, 34) + ".Tabit"; d["stratumpass"] = maxLen ? str(5, 63) : "x";
    d["stratumesub"] = 0; d["stratumtls"] = 0;
    d["fbstratumurl"] = maxLen ? str(6, 127) : "public-pool.io"; d["fbstratumport"] = 21496;
    d["fbstratumuser"] = maxLen ? str(7, 127) : str(7, 34) + ".Tabit"; d["fbstratumpass"] = maxLen ? str(8, 63) : "x";
    d["fbstratumesub"] = 0; d["fbstratumtls"] = 0; d["stratumdiff"] = 0; d["stratum_keep"] = 0;
    d["asicfrequency"] = 600; d["asicvoltage"] = 1150; d["asicjobinterval"] = 1200; d["flipscreen"] = 0; d["invertscreen"] = 0;
    d["pwmfanpol"] = 0; d["autofanspeed"] = 2; d["fanspeed"] = 100; d["selftest"] = 0; d["autoscreenoff"] = 0; d["overheat_temp"] = 70;
    d["influx_enable"] = 0; d["influx_url"] = maxLen ? str(9, 100) : ""; d["influx_token"] = maxLen ? str(10, 88) : ""; d["influx_port"] = 8086;
    d["influx_bucket"] = "bitaxe"; d["influx_org"] = "org"; d["influx_prefix"] = "mining";
    d["pid_temp"] = 55; d["pid_p"] = 600; d["pid_i"] = 10; d["pid_d"] = 100; d["fan1speed"] = 100; d["fan1mode"] = 2;
    d["fan1_pid_temp"] = 55; d["fan1_pid_p"] = 600; d["fan1_pid_i"] = 10; d["fan1_pid_d"] = 100; d["fan1_overheat"] = 80; d["fan_pid_max"] = 1;
    d["mempool_url"] = "https://mempool.space"; d["mempool_cust"] = 0;
    d["alrt_disc_en"] = 0; d["alrt_disc_url"] = maxLen ? str(11, 120) : ""; d["alrt_disc_bf_en"] = 1; d["alrt_disc_bd_en"] = 0; d["alrt_disc_cb_en"] = 0;
    d["block_found_en"] = 1; d["swarmconfig"] = maxLen ? str(12, 200) : "[]"; d["can_enabled"] = 0; d["vr_frequency"] = 0;
    d["totalblocks"] = 1; d["bestdiff"] = 49100000ULL * 1000; d["cb_verify_mode"] = 0; d["cb_max_fee"] = 30; d["cb_vfy_force"] = 0;
    d["fb_cb_vfy_mode"] = 0; d["fb_cb_max_fee"] = 30; d["fb_cb_vfy_frc"] = 0;
    d["otp_secret"] = str(13, 32); d["otp_enabled"] = 0; d["otp_last_step"] = 1796800000ULL; d["otp_used_mask"] = 0; d["otp_sess_key"] = str(14, 64); d["otp_boot_id"] = 123456789ULL;
    d["pool_balance"] = 50; d["pool_mode"] = 0; d["sv2_proto"] = 0; d["sv2_auth_pk"] = ""; d["sv2_chan_type"] = 0;
    d["fbsv2_proto"] = 0; d["fbsv2_authpk"] = ""; d["fbsv2_chtype"] = 0;
    // hcukOS misc
    d["hc_en"] = 1; d["hc_rchk"] = 15; d["hc_mname"] = "Tabit"; d["hc_pcur"] = "GBP"; d["hc_qrurl"] = maxLen ? str(15, 200) : "https://solo.fenixpool.io/stats";
    d["hc_lrot"] = 1; d["hc_lrots"] = 10; d["hc_arbh"] = 0; d["hc_al_pb"] = 1; d["hc_al_nb"] = 2; d["hc_al_lcd"] = 1; d["hc_al_web"] = 1;
    d["hc_al_wh"] = 1; d["hc_al_whb"] = 1; d["hc_al_whn"] = 1; d["hc_al_url"] = maxLen ? str(16, 300) : "https://discord.com/api/webhooks/123456789012345678/" + str(16, 68);
    d["hc_qh_en"] = 1; d["hc_qh_wk"] = 1; d["hc_qh_d"] = 127; d["hc_qh_s"] = 1380; d["hc_qh_e"] = 420;
    d["hc_spl_mode"] = 1; d["hc_spl_fix"] = 0; d["hc_spl_run"] = 0; d["hc_spl_sec"] = 8; d["hc_spl_idle"] = 30; d["hc_spl_logo"] = 1; d["hc_lcd"] = 1;
    // slots 1..6 and backups 1..6
    for (int s = 0; s < hc::NUM_SLOTS; s++) {
        char k[24];
        auto sk = [&](const char *f) { snprintf(k, sizeof k, "hc_s%d_%s", s + 1, f); return k; };
        auto bk = [&](const char *f) { snprintf(k, sizeof k, "hc_b%d_%s", s + 1, f); return k; };
        d[sk("name")] = maxLen ? str(100 + s, 24) : (s < 3 ? "DGB solo" : "AUR solo"); d[sk("coin")] = s < 3 ? 4 : 8; d[sk("en")] = 1;
        d[sk("cbv")] = 2; d[sk("cbf")] = 30; d[sk("cbx")] = 1;
        if (s >= 2) {
            d[sk("url")] = maxLen ? str(200 + s, 127) : "solo.fenixpool.io"; d[sk("port")] = 3333;
            d[sk("user")] = maxLen ? str(300 + s, 127) : str(300 + s, 34) + ".Tabit"; d[sk("pass")] = maxLen ? str(400 + s, 63) : "x";
            d[sk("tls")] = 1; d[sk("esub")] = 1;
        }
        d[bk("en")] = 1; d[bk("url")] = maxLen ? str(500 + s, 127) : "backup.pool.example.org"; d[bk("port")] = 3333;
        d[bk("user")] = maxLen ? str(600 + s, 127) : str(600 + s, 34) + ".Tabit"; d[bk("pass")] = maxLen ? str(700 + s, 63) : "x";
        d[bk("tls")] = 1; d[bk("esub")] = 1; d[bk("cbv")] = 2; d[bk("cbf")] = 30; d[bk("cbx")] = 1;
    }
    // base profile + 8 schedules, stored as JSON strings inside the document (as hc_config.cpp does)
    {
        hc::PoolProfile p; for (int i = 0; i < 6; i++) { p.centi[i] = i < 5 ? 1666 : 1670; p.pct[i] = 17; } p.onMask = 0x3f;
        JsonDocument pd; hc::profileToJson(p, pd.to<JsonObject>()); std::string out; serializeJson(pd, out); d["hc_base"] = out;
        JsonDocument sd; JsonArray arr = sd.to<JsonArray>();
        for (int i = 0; i < hc::MAX_SCHEDULES; i++) {
            JsonObject o = arr.add<JsonObject>();
            o["name"] = maxLen ? str(800 + i, 23) : "Night turbo"; o["enabled"] = true; o["days"] = 127; o["start"] = 60 * i; o["end"] = 60 * i + 30;
            o["frequency"] = 650; o["coreVoltage"] = 1200; o["pause"] = false; hc::profileToJson(p, o["profile"].to<JsonObject>());
        }
        std::string so; serializeJson(sd, so); d["hc_sched"] = so;
    }
}

} // namespace gen
