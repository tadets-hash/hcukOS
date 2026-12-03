# hcukOS beta6: hardware test checklist (NerdQX)

## Verified on the build box (not yet on a real miner)
See the end of this file for the numbers (sizes, tests, memory). Everything below needs the real miner.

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
