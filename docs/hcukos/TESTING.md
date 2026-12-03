# hcukOS v1.0.0-alpha.1: hardware test checklist (NerdQX)

OTA from beta6 the usual way (`www.bin` then `esp-miner-NerdQX.bin`). System should show `hcukOS v1.0.0-alpha.1`.

## Verified on the build box
- Firmware build clean (ESP-IDF 5.3.6). App **4,033,408 B**, **160,896 B (3.84 %) free** in the 4 MB slot.
- www.bin: 3 MB image; web content **2,630,984 B (83.6 %)** of the partition.
- DIRAM 154,915 B (45.33 %), IRAM 16,383/16,384 — unchanged from beta6.
- Host tests: core 37, beta2 81, beta3 32, beta4 71, lock order OK, beta5 212, beta6 151, **beta6.1 129**: all pass (logo layout, read-back CRC, and Home-box priority included).
- Factory-reset image covers `0x0` through `0xFC4000`. NVS at `0x9000` and both logo areas (`0xFB7000`, `0xFBC000`) are blank (`0xFF`).


## Best Shares chart
- [ ] Best Shares page: the orange graph is titled "Best share each day · last 31 days", has a short explanation, a Difficulty y-axis with units, date ticks, a legend, and a hover tooltip (difficulty, time, worker, pool). It is not a huge unlabelled block.

## Pool names (the bug)
- [ ] Pools page: set Name on at least two pools (e.g. Sharon, Joshua), Save, confirm they are still there after the page reloads.
- [ ] Restart from the System page (or power-cycle after ~5 s). Names are still there on the Pools page, the dashboard tabs and the LCD.
- [ ] Change a Coin dropdown from Auto to BTC (or another coin), Save, restart: the dropdown is still set, and "now:" matches.
- [ ] Change a host or worker as well, Save, restart: host/worker and the names all stay. This checks that other pool settings still persist.
- [ ] After Save, no red toast about flash / NVS.

## LCD Home logo (the bug)
- [ ] Splash Images: if "Show my images in the logo tile" is ticked and at least one splash image is stored, upload a clearly different LCD Home logo. The Home box should change to your logo within a few seconds (no reboot). It must not keep rotating the splash thumbs.
- [ ] Reboot: the custom Home logo is still in the box. The web card badge says "custom" and the preview matches what you uploaded.
- [ ] Reset to HashChaserUK: the default logo returns. If logo-tile is still on and splash images exist, the thumbs may resume in the box after that.
- [ ] A failed flash write must show a red error, not "Home logo saved".

## Web header logo (must still work)
- [ ] Settings → Custom header logo: upload a picture. The banner at the top changes at once, survives a reload and a reboot, and Reset brings HashChaserUK back.

## Factory-reset package
- [ ] Follow `FLASHING-FACTORY.md` (one row at `0x0` only). After the flash the miner is in AP mode. WiFi, pools, names, the LCD Home logo and the web header logo are gone (defaults). Re-enter WiFi and pools on the AP setup.

Also re-check the beta6 items if you have time (coin `?`, reset history vs all-time, apply splash, worker warning).


---

# hcukOS beta6: hardware test checklist (NerdQX)

## Verified on the build box (not yet on a real miner)
- **App:** esp-miner.bin 4,030,272 B in the 4,194,304 B slot, **164,032 B (3.91 %) free** (beta5 had 4.1 %).
- **www.bin:** 3 MB partition image; web content 2,616,733 B = **83 % of the partition used, 17 % free**. Angular production build has no errors.
- **Static RAM:** DIRAM 154,915 B (45.3 %), +152 B vs beta5. IRAM 16,383/16,384 (as before).
- **PSRAM (runtime):** unchanged from beta5, plus 2 × 15,808 B (home logo double buffer, allocated only when a custom logo exists), plus a temporary buffer of up to 30 KB during a header-logo upload (freed straight after).
- **Flash:** home logo 0xFB7000 (20 KB), header logo 0xFBC000 (32 KB), ending 0xFC4000. 16 MB flash, so the area is free. Each logo has a header with magic and CRC, written last, so a half-written or garbage area counts as "no logo".
- **Host tests:** core 37, beta2 81, beta3 32, beta4 71, lock order OK, beta5 212, **beta6 151**: all pass. The beta6 tests include the real mainnet coinbases (OCEAN, Foundry, SpiderPool, AntPool).
- **LCD (real `hc_screens.cpp` + the firmware's LVGL on the host):** home screen with default, custom and reset logo (previews/compare-lcd-home-logo.png); 200 logo swaps showed **0 bytes** of LVGL heap growth.
- **Web:** headless Chrome against a mocked API: previews/web-*.png (pools with Coin column and duplicate-worker warning, dashboard P5 `?` and P6 XEC, best shares with both reset buttons, splash with Apply and Home logo, settings with header logo).
- Not testable here: the real device (OTA, flash areas, live LCD update, real pools). Everything below needs the miner.

## 1. OTA from beta5 (FLASHING.md A)
- [ ] www.bin, then esp-miner-NerdQX.bin. System shows `hcukOS v1.1.3-hc.beta6`
- [ ] WiFi, pools, schedules, splash images and Best Shares are kept. Pool coins are all "Auto"

## 2. Coin per pool
- [ ] Pools page: new Coin column; each row says `now: …`. Pools that mine BTC with a segwit (`bc1…`) address show BTC once the first job has arrived and the clock is synced
- [ ] A pool with a legacy-only (`1…`/`3…`) payout shows `?` on the Dashboard tab. Set it to BTC by hand: tab, reward and odds switch to BTC
- [ ] A non-BTC pool (BCH/XEC/DGB…): set the coin by hand, or see it auto-detected by name/host/address. Dashboard tab shows that ticker, the reward in that coin's unit (XEC has 2 decimals), and the odds use its own network difficulty (Best Shares → Odds)
- [ ] Set a coin by hand, save, reboot: still set. Set back to Auto: detection comes back
- [ ] Alerts (Test and real ones) say the pool's coin, not BTC

## 3. Best Shares
- [ ] **Reset history** (confirm): day/week/month/year and Top Shares clear; **All Time stays**. Reboot: still there
- [ ] **Reset all-time best** (own confirm): All Time clears. Reboot: it stays cleared (it does not come back from the stock value)
- [ ] The dashboard's stock "reset stats" still clears everything

## 4. Splash Images
- [ ] Upload a new image to a slot, press **Apply to running screen**: within ~5 s the Image screen / logo box shows it, no reboot
- [ ] Press button 1 on the LCD to reach the Image screen; the applied picture is the one shown

## 5. LCD home logo
- [ ] Splash Images → LCD Home logo → choose a picture → **Upload & apply**: the Home screen logo box changes within a few seconds, no reboot
- [ ] Reboot: the logo is still there. OTA a second time (or re-flash app only): still there
- [ ] Reset → HashChaserUK logo comes back at once
- [ ] Upload ~10 different images in a row, with the LCD cycling screens: no glitch, no reset. `/api/v2/hc/mem` shows free internal heap and min free steady
- [ ] Safe mode (3 bad boots) shows the stock theme: the custom logo is not shown there. Expected

## 6. Web header logo
- [ ] Settings → Custom header logo → choose a picture: banner at the top is replaced at once (all pages), survives reload and reboot
- [ ] Reset → HashChaserUK banner returns. Footer / System page credits (hcukOS, IxTech, NerdOS, phil31) always present
- [ ] A picture over 30,000 bytes after scaling is refused with a message; a non-image file is refused

## 7. Pools page hints
- [ ] Name hint: "local label only". Two enabled pools on the same host with identical Worker show the warning; adding `.suffix` to one removes it. Disabled pools and different hosts never trigger it

## 8. Stability
- [ ] ≥ 1 h with 6 pools and the dashboard open: no resets or TWDT. Note `/api/v2/hc/mem` (PSRAM is about 32 KB lower when a custom logo is loaded)

## Logs worth sending back
`hc_beta5`, `hc_logo`, `hc_lcd`, `hc_splash`, `TDisplayS3`, `hc_guard`, `hc-stratum`, `httpd` lines, the `/api/v2/hc/mem` JSON, and any backtrace (decode with the .elf).
