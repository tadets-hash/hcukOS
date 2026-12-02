# hcukOS beta4 — hardware test checklist (NerdQX)

**Build:**
- firmware 3,987,488 B, with 206,816 B (4.9 %) of the 4 MB slot free;
- www.bin 3 MB image (2.53 MB of web content);
- clean ESP-IDF 5.3.6 build.

**Host tests:**
- `test_hc_core` 37/37;
- `test_hc_beta2` 81/81;
- `test_hc_beta3` 32/32;
- `test_hc_beta4` 71/71 (split widths, worker part, worker table);
- `test_lock_order` deadlock-free.

**Previews:**
- web previews come from a mocked API in headless Chrome;
- LCD previews come from the real `hc_screens.cpp` and the firmware's LVGL on the host.

**Not run on a real miner yet.**

## 1. OTA update from beta3 (FLASHING.md A)
- [ ] www.bin then esp-miner-NerdQX.bin via the Legacy card. It restarts by itself, or after a power-cycle
- [ ] System shows `hcukOS v1.1.3-hc.beta4`. WiFi, pools, multi-pool, schedules, Best Shares and splash images are all still there

## 2. Start-up with 6 pools (item 7)
- [ ] Power-cycle with 6 pools enabled. The web UI loads in **≤ 30 s** and stays responsive while pools connect
- [ ] The serial log has **no** `httpd_accept_conn: error in accept (23)`, which was the beta3 symptom
- [ ] The pools connect about 1.5 s apart, and the pings start about 9 s apart

## 3. Pools page (items 1–3)
- [ ] Clear gap between the TH/s number and the MHz/mV/schedule line
- [ ] The split bar shows a labelled segment for every enabled pool. Break one: it turns hatched "Pn OFF/REDIST"
- [ ] Toggling the manager checkbox shows "Save & restart now". It saves and restarts

## 4. Dashboard and logos (items 4–6)
- [ ] Multi-pool on: total, split and one card per enabled pool (up to 6) with share %, hashrate and status.
      The stock pool row is hidden. Multi-pool off: the stock dashboard is back
- [ ] No NerdQX logo at the top left. Bottom right: hcukOS · forked from NerdOS + Powered by IxTech (with the logo)
- [ ] System: four even credit columns. The X icons open @IxTechCrypto, @trendkraft and @Pmaxsd; phil31 shows "—"

## 5. LCD (items 8–9)
- [ ] 15–60 s after boot the LCD switches from the stock screen to the hcukOS home screen. Its numbers match the web
      (hashrate, temps, split %)
- [ ] Button 1 cycles Home → Pools → Temps → Best → Image → stock screens → Home
- [ ] Upload 2 splash images. The Image screen and logo tile rotate every N s. Idle slideshow mode starts after the
      idle time on Home
- [ ] Untick "hcukOS LCD screens" → restart → the beta3 stock-recoloured screens. Tick again → hcukOS screens
- [ ] Serial (`TDisplayS3`): `hcukOS screens built in … ms, LVGL task stack free … bytes`. Splash page LCD status: `active`

## 6. Best Shares (item 10)
- [ ] New best shares show the worker part only (e.g. `wmu5`), plus `P{slot} · pool name`, on all 5 period cards and both tables
- [ ] No wallet address anywhere. A username without a dot shows `default`. Shares from before beta4 show "—"

## Logs worth sending back
`hc_lcd`, `TDisplayS3`, `hc_guard`, `hc-stratum`, `hashchaser`, `httpd` lines, plus any backtrace (decode it with the .elf).
