// hcukOS beta6.1: pool Name (and Coin) must survive a save + "reboot" (JSON round-trip)
// g++ -std=c++17 -Imain/hashchaser -Icomponents/arduinojson test/hcukos/test_hc_beta6_1.cpp -o /tmp/t61 && /tmp/t61
#include <stdio.h>
#include <string.h>
#include <string>
#include <map>
#include "ArduinoJson.h"
#include "hc_coin.h"

static int g_ok = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_ok++; else { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

// must match hc_config.cpp key()
static void slotKey(char *buf, size_t len, int slot, const char *field)
{
    snprintf(buf, len, "hc_s%d_%s", slot + 1, field);
}

// ESP-IDF NVS keys are at most 15 characters (NVS_KEY_NAME_MAX_SIZE-1). The
// live config is a JSON blob, but we still keep keys short so a fallback
// individual write would not be silently dropped.
static void checkKeyLen(const char *k)
{
    CHECK(k && k[0] && strlen(k) <= 15);
}

// Mirror of saveSlot's name + coin handling, against an in-memory JSON doc
// (the same store Config uses). Then serialize, clear, deserialize — a reboot.
static void applyNameCoin(JsonDocument &cfg, int slot, JsonObjectConst o)
{
    char k[24];
    if (!o["name"].isNull()) {
        const char *src = o["name"].as<const char *>();
        char name[25];
        snprintf(name, sizeof(name), "%s", src ? src : "");
        for (char *c = name; *c; c++) if ((unsigned char) *c < 0x20) *c = ' ';
        slotKey(k, sizeof(k), slot, "name");
        cfg[k] = name;
    }
    if (o["coin"].is<const char *>()) {
        int cid = hc::coinFromTicker(o["coin"].as<const char *>());
        if (cid >= 0) {
            slotKey(k, sizeof(k), slot, "coin");
            cfg[k] = (uint16_t) cid;
        }
    }
}

int main()
{
    using namespace hc;
    const char *fields[] = {"name", "coin", "url", "user", "pass", "port", "tls", "esub", "en", nullptr};
    for (int slot = 0; slot < 6; slot++) {
        for (int f = 0; fields[f]; f++) {
            char k[24];
            slotKey(k, sizeof(k), slot, fields[f]);
            checkKeyLen(k);
        }
        char b[24];
        snprintf(b, sizeof(b), "hc_b%d_user", slot + 1);
        checkKeyLen(b);
    }
    CHECK(strlen("hc_s1_name") == 10);
    CHECK(strlen("hc_s6_coin") == 10);

    // API body like the Pools page POST (name + coin + other settings)
    const char *body =
        "{"
        "\"enabled\":true,\"recheckMin\":15,"
        "\"slots\":["
        "{\"slot\":1,\"name\":\"Sharon\",\"url\":\"pool.example.com\",\"port\":3333,"
        "\"user\":\"bc1qtest.p1\",\"tls\":false,\"enonceSubscribe\":false,\"enabled\":true,\"coin\":\"Auto\"},"
        "{\"slot\":2,\"name\":\"Joshua\",\"url\":\"solo.example.com\",\"port\":3333,"
        "\"user\":\"bc1qtest.p2\",\"tls\":false,\"enonceSubscribe\":false,\"enabled\":true,\"coin\":\"BTC\"},"
        "{\"slot\":6,\"name\":\"\",\"url\":\"\",\"port\":3333,"
        "\"user\":\"\",\"tls\":false,\"enonceSubscribe\":false,\"enabled\":false,\"coin\":\"XEC\"}"
        "]}";

    JsonDocument req;
    CHECK(deserializeJson(req, body) == DeserializationError::Ok);
    JsonObjectConst s0 = req["slots"][0];
    CHECK(s0["name"].is<const char *>());
    CHECK(s0["name"].as<const char *>() && strcmp(s0["name"].as<const char *>(), "Sharon") == 0);
    CHECK(!s0["name"].isNull());
    // as<const char*>() also works (the path saveSlot now uses)
    CHECK(strcmp(s0["name"].as<const char *>(), "Sharon") == 0);

    JsonDocument cfg;
    // pre-existing other settings that must still be there after the reboot
    cfg["stratumurl"] = "pool.example.com";
    cfg["stratumuser"] = "bc1qtest.p1";
    for (JsonObjectConst s : req["slots"].as<JsonArrayConst>()) {
        int slot = s["slot"].as<int>() - 1;
        CHECK(slot >= 0 && slot < 6);
        applyNameCoin(cfg, slot, s);
    }

    CHECK(cfg["hc_s1_name"].as<std::string>() == "Sharon");
    CHECK(cfg["hc_s2_name"].as<std::string>() == "Joshua");
    CHECK(cfg["hc_s6_name"].as<std::string>() == "");
    CHECK((int) cfg["hc_s1_coin"].as<uint16_t>() == COIN_AUTO);
    CHECK((int) cfg["hc_s2_coin"].as<uint16_t>() == COIN_BTC);
    CHECK((int) cfg["hc_s6_coin"].as<uint16_t>() == COIN_XEC);

    // "reboot": persist the document, then load a fresh one
    std::string blob;
    serializeJson(cfg, blob);
    CHECK(blob.find("\"hc_s1_name\":\"Sharon\"") != std::string::npos);
    CHECK(blob.find("\"hc_s2_name\":\"Joshua\"") != std::string::npos);

    JsonDocument loaded;
    CHECK(deserializeJson(loaded, blob) == DeserializationError::Ok);
    CHECK(loaded["hc_s1_name"].as<std::string>() == "Sharon");
    CHECK(loaded["hc_s2_name"].as<std::string>() == "Joshua");
    CHECK(loaded["stratumurl"].as<std::string>() == "pool.example.com");
    CHECK(loaded["stratumuser"].as<std::string>() == "bc1qtest.p1");
    CHECK((int) loaded["hc_s2_coin"].as<uint16_t>() == COIN_BTC);
    CHECK((int) loaded["hc_s6_coin"].as<uint16_t>() == COIN_XEC);

    // empty name is stored (clears a previous label)
    JsonDocument req2;
    CHECK(deserializeJson(req2, "{\"slots\":[{\"slot\":1,\"name\":\"\"}]}") == DeserializationError::Ok);
    applyNameCoin(loaded, 0, req2["slots"][0]);
    CHECK(loaded["hc_s1_name"].as<std::string>() == "");

    printf("beta6.1: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
