// hcukOS beta6.1: pool Name (and Coin) must survive a save + "reboot" (JSON round-trip)
// g++ -std=c++17 -Imain/hashchaser -Icomponents/arduinojson test/hcukos/test_hc_beta6_1.cpp -o /tmp/t61 && /tmp/t61
#include <stdio.h>
#include <string.h>
#include <string>
#include <map>
#include "ArduinoJson.h"
#include "hc_coin.h"
#include "hc_logo_fmt.h"
#include <vector>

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

    // ----- LCD Home logo: flash layout, read-back + CRC, box priority -----
    CHECK(hc::LOGO_FLASH_BASE == 0xFB7000u);
    CHECK(hc::LOGO_HOME_AREA == 0x5000u);
    CHECK(hc::LOGO_HEADER_AREA == 0x8000u);
    CHECK(hc::LOGO_FLASH_END == 0xFC4000u);
    CHECK(hc::LOGO_HDR_SIZE == 48);
    CHECK(sizeof(hc::LogoHdr) == 48);
    CHECK((hc::LOGO_FLASH_BASE % hc::LOGO_SECTOR) == 0);
    CHECK((hc::LOGO_HOME_AREA % hc::LOGO_SECTOR) == 0);
    CHECK((hc::LOGO_HEADER_AREA % hc::LOGO_SECTOR) == 0);
    CHECK(hc::logoAreaBase(0) == 0xFB7000u);
    CHECK(hc::logoAreaBase(1) == 0xFBC000u);
    CHECK(hc::LOGO_FLASH_END <= 0x1000000u); // 16 MB
    const uint32_t coredump_end = 0xF12000u + 0x10000u; // otadata 8K at 0xF10000, then 64K coredump
    CHECK(0xF30000u >= coredump_end);
    CHECK(0xFB7000u == 0xF30000u + 5u * 0x1B000u); // splash slots then home logo
    CHECK(104 * 76 * 2 == 15808);
    CHECK(15808u + hc::LOGO_HDR_SIZE <= hc::LOGO_HOME_AREA);
    CHECK(30000u + hc::LOGO_HDR_SIZE <= hc::LOGO_HEADER_AREA);

    // factory-reset image must cover NVS (0x9000) and both logo areas
    CHECK(0x9000u + 0x6000u <= 0xF000u);
    CHECK(0xFB7000u + hc::LOGO_HOME_AREA == 0xFBC000u);
    CHECK(0xFBC000u + hc::LOGO_HEADER_AREA == hc::LOGO_FLASH_END);

    auto crc32_le = [](uint32_t crc, const uint8_t *buf, size_t len) -> uint32_t {
        crc = ~crc;
        for (size_t i = 0; i < len; i++) {
            crc ^= buf[i];
            for (int b = 0; b < 8; b++)
                crc = (crc & 1u) ? (crc >> 1) ^ 0xEDB88320u : (crc >> 1);
        }
        return ~crc;
    };
    const char *std9 = "123456789";
    CHECK(crc32_le(0, (const uint8_t *) std9, 9) == 0xCBF43926u);

    // incremental CRC matches a single-shot CRC (runtime loader vs chunked save)
    std::vector<uint8_t> payload(15808);
    for (size_t i = 0; i < payload.size(); i++) payload[i] = (uint8_t) (i * 13u + 7u);
    uint32_t one = crc32_le(0, payload.data(), payload.size());
    uint32_t acc = 0;
    for (size_t off = 0; off < payload.size(); off += 4096) {
        size_t n = payload.size() - off < 4096 ? payload.size() - off : 4096;
        acc = crc32_le(acc, payload.data() + off, n);
    }
    CHECK(acc == one);

    struct FakeFlash {
        std::vector<uint8_t> mem;
        bool fail_write_at_hdr = false;
        bool corrupt_payload = false;
        explicit FakeFlash(size_t n) : mem(n, 0xAA) {}
        bool erase(uint32_t off, uint32_t sz) {
            if (off + sz > mem.size()) return false;
            for (uint32_t i = 0; i < sz; i++) mem[off + i] = 0xFF;
            return true;
        }
        bool write(uint32_t off, const uint8_t *p, size_t n) {
            if (off + n > mem.size()) return false;
            if (fail_write_at_hdr && off == 0) return false;
            for (size_t i = 0; i < n; i++) mem[off + i] &= p[i]; // flash can only clear bits
            if (corrupt_payload && off == hc::LOGO_HDR_SIZE) mem[off] ^= 0x01;
            return true;
        }
        bool read(uint32_t off, uint8_t *p, size_t n) {
            if (off + n > mem.size()) return false;
            for (size_t i = 0; i < n; i++) p[i] = mem[off + i];
            return true;
        }
    };

    uint8_t bounce[4096];
    FakeFlash home(hc::LOGO_HOME_AREA);
    int rc = hc::logoCommitAndVerify(
        bounce, sizeof(bounce), payload.data(), payload.size(), 0, "image/rgb565",
        crc32_le,
        [&](uint32_t o, uint32_t s) { return home.erase(o, s); },
        [&](uint32_t o, const uint8_t *p, size_t n) { return home.write(o, p, n); },
        [&](uint32_t o, uint8_t *p, size_t n) { return home.read(o, p, n); });
    CHECK(rc == 0);
    hc::LogoHdr hdr;
    memcpy(&hdr, home.mem.data(), sizeof(hdr));
    CHECK(hdr.magic == hc::LOGO_MAGIC);
    CHECK(hdr.version == 1);
    CHECK(hdr.kind == 0);
    CHECK(hdr.len == payload.size());
    CHECK(hdr.crc == one);
    CHECK(memcmp(home.mem.data() + hc::LOGO_HDR_SIZE, payload.data(), payload.size()) == 0);

    // header written last: a failed header write leaves the area invalid
    FakeFlash nohdr(hc::LOGO_HOME_AREA);
    nohdr.fail_write_at_hdr = true;
    rc = hc::logoCommitAndVerify(
        bounce, sizeof(bounce), payload.data(), payload.size(), 0, "",
        crc32_le,
        [&](uint32_t o, uint32_t s) { return nohdr.erase(o, s); },
        [&](uint32_t o, const uint8_t *p, size_t n) { return nohdr.write(o, p, n); },
        [&](uint32_t o, uint8_t *p, size_t n) { return nohdr.read(o, p, n); });
    CHECK(rc == -3);
    uint32_t magic_left;
    memcpy(&magic_left, nohdr.mem.data(), 4);
    CHECK(magic_left != hc::LOGO_MAGIC); // still 0xFF after erase, header not committed

    // read-back CRC mismatch is reported (does not return "ok")
    FakeFlash bad(hc::LOGO_HOME_AREA);
    bad.corrupt_payload = true;
    rc = hc::logoCommitAndVerify(
        bounce, sizeof(bounce), payload.data(), payload.size(), 0, "",
        crc32_le,
        [&](uint32_t o, uint32_t s) { return bad.erase(o, s); },
        [&](uint32_t o, const uint8_t *p, size_t n) { return bad.write(o, p, n); },
        [&](uint32_t o, uint8_t *p, size_t n) { return bad.read(o, p, n); });
    CHECK(rc == -4);

    // a header logo (shorter, with a mime) uses the same path
    std::vector<uint8_t> png(64, 0x89);
    png[0] = 0x89; png[1] = 'P'; png[2] = 'N'; png[3] = 'G';
    FakeFlash header(hc::LOGO_HEADER_AREA);
    rc = hc::logoCommitAndVerify(
        bounce, sizeof(bounce), png.data(), png.size(), 1, "image/png",
        crc32_le,
        [&](uint32_t o, uint32_t s) { return header.erase(o, s); },
        [&](uint32_t o, const uint8_t *p, size_t n) { return header.write(o, p, n); },
        [&](uint32_t o, uint8_t *p, size_t n) { return header.read(o, p, n); });
    CHECK(rc == 0);
    memcpy(&hdr, header.mem.data(), sizeof(hdr));
    CHECK(hdr.kind == 1);
    CHECK(hdr.len == 64);
    CHECK(strncmp(hdr.mime, "image/png", 9) == 0);

    // custom home logo always wins over the splash logo-tile slideshow
    const char *brand = "brand", *custom = "custom", *thumb = "thumb";
    CHECK(hc::logoBoxSource(custom, thumb, brand, true, 3) == custom);
    CHECK(hc::logoBoxSource(custom, thumb, brand, false, 3) == custom);
    CHECK(hc::logoBoxSource(nullptr, thumb, brand, true, 3) == thumb);
    CHECK(hc::logoBoxSource(nullptr, thumb, brand, true, 0) == brand);
    CHECK(hc::logoBoxSource(nullptr, nullptr, brand, true, 3) == brand);
    CHECK(hc::logoBoxSource(nullptr, thumb, brand, false, 3) == brand);

    printf("beta6.1: %d ok, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
