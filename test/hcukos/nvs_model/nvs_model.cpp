// v2.0.0-alpha.3: host model of the real 24 KB NVS partition (real ESP-IDF NVS code, 6 sectors) with the other
// users present. BEFORE (alpha.2): the whole settings document is one json_cfg blob -> a 6+6 config cannot be rewritten.
// AFTER (alpha.3): only the small slim copy lives in NVS -> thousands of rewrites with headroom.
#include "catch.hpp"
#include "nvs_partition.hpp"
#include "nvs_partition_manager.hpp"
#include "spi_flash_emulation.h"
#include "nvs.h"
#include <memory>
#include <string>
#include <vector>
#include "ArduinoJson.h"
#include "hc_core.h"
#include "hc_profile.h"
#include "hc_cfgdoc_gen.h"
#include "hc_cfgstore.h"
using namespace std;
class PE : public nvs::Partition {
public:
  PE(SpiFlashEmulator *e, size_t sz):emu(e),size(sz){}
  const char *get_partition_name() override { return "nvs"; }
  esp_err_t read_raw(size_t o, void*d, size_t n) override { return emu->read((uint32_t*)d,o,n)?ESP_OK:ESP_ERR_FLASH_OP_FAIL; }
  esp_err_t read(size_t o, void*d, size_t n) override { return read_raw(o,d,n); }
  esp_err_t write_raw(size_t o, const void*s, size_t n) override { return emu->write(o,(const uint32_t*)s,n)?ESP_OK:ESP_ERR_FLASH_OP_FAIL; }
  esp_err_t write(size_t o, const void*s, size_t n) override { return write_raw(o,s,n); }
  esp_err_t erase_range(size_t o, size_t n) override { return emu->erase(o/4096)?ESP_OK:ESP_ERR_FLASH_OP_FAIL; }
  uint32_t get_size() override { return size; }
  uint32_t get_address() override { return 0; }
  bool get_readonly() override { return false; }
  SpiFlashEmulator *emu; size_t size;
};
static esp_err_t putBlob(const char *ns, const char *k, const void *data, size_t n)
{
  nvs_handle h; if (nvs_open(ns, NVS_READWRITE, &h) != ESP_OK) return ESP_FAIL;
  esp_err_t e = nvs_set_blob(h, k, data, n); if (e == ESP_OK) e = nvs_commit(h); nvs_close(h); return e;
}
static void stats(const char *tag)
{
  nvs_stats_t st; nvs_get_stats("nvs", &st);
  printf("NVS %-28s used=%zu free=%zu total=%zu entries\n", tag, st.used_entries, st.free_entries, st.total_entries);
}
TEST_CASE("alpha2 vs alpha3 settings in NVS") {
  SpiFlashEmulator emu(6);
  PE part(&emu, 6*4096);
  REQUIRE(nvs::NVSPartitionManager::get_instance()->init_custom(&part, 0, 6) == ESP_OK);
  vector<uint8_t> junk(3000, 0x5a);
  REQUIRE(putBlob("phy","cal_data",junk.data(),1894) == ESP_OK);
  REQUIRE(putBlob("phy","cal_mac",junk.data(),6) == ESP_OK);
  REQUIRE(putBlob("hcbest","store",junk.data(),2888) == ESP_OK);
  REQUIRE(putBlob("hcbest","workers",junk.data(),516) == ESP_OK);
  REQUIRE(putBlob("hchist","hourly",junk.data(),2364) == ESP_OK);
  stats("other users only");

  JsonDocument full; gen::build(full, false); std::string fullS; serializeJson(full, fullS);
  JsonDocument maxd; gen::build(maxd, true); std::string maxS; serializeJson(maxd, maxS);
  // alpha.2 behaviour: the whole document as one blob
  bool fits = true;   // a save is a rewrite of the existing key (old + new copy must coexist while it is written)
  for (int i = 0; i < 3 && fits; i++) fits = putBlob("main","json_cfg",fullS.data(),fullS.size()) == ESP_OK;
  printf("BEFORE: realistic 6+6 doc %zu B as one NVS blob: %s; max-length doc %zu B: %s\n", fullS.size(), fits ? "fits" : "FAILS on rewrite (NVS full)",
         maxS.size(), putBlob("main","json_cfg",maxS.data(),maxS.size()) == ESP_OK ? "fits" : "FAILS (NVS full)");
  CHECK(!fits);
  // alpha.3: only the non-hcukOS keys (+ token) stay in NVS
  JsonDocument slim; for (JsonPairConst kv : maxd.as<JsonObjectConst>()) if (hc::cfgSlimKeep(kv.key().c_str())) slim[kv.key()] = kv.value();
  slim["_cfgtok"] = 4021735425u;
  std::string slimS; serializeJson(slim, slimS);
  int okCount = 0;
  for (int i = 0; i < 3000; i++) { slim["fanspeed"] = i % 100; slimS.clear(); serializeJson(slim, slimS); if (putBlob("main","json_cfg",slimS.data(),slimS.size()) == ESP_OK) okCount++; }
  stats("AFTER (slim copy written)");
  printf("AFTER: slim copy (max-length stock fields) %zu B, 3000 rewrites ok=%d\n", slimS.size(), okCount);
  CHECK(okCount == 3000);
  // headroom: the slim copy could grow ~2.5x and still rewrite
  std::string bigger = slimS + std::string(slimS.size() * 3 / 2, ' ');
  CHECK(putBlob("main","json_cfg",bigger.data(),bigger.size()) == ESP_OK);
}
