# hcukOS beta3 — hardware test checklist (NerdQX)

Firmware and web UI build cleanly with ESP-IDF 5.3.6 (app 0x3C0320 bytes, 6 % of the 4 MB slot free). Host unit tests:
- `test_hc_core` 37/37;
- `test_hc_beta2` 81/81 (split, redistribution, backups, recheck, boot guard, lock watchdog);
- `test_hc_beta3` 32/32 (percentage-only profiles and migration from locked/overflow, start-up watchdog, display-init
  crash policy, health gate);
- `test_lock_order`: the beta1 deadlock is reproduced, and the fixed order is deadlock-free.

**Not run on a real miner yet.** QEMU cannot emulate the S3's octal PSRAM. Test in this order and stop at the first
failure. Please send the USB serial log if anything fails.

## 1. First boot after the USB flash (FLASHING.md section A)
- [ ] Within ~1 min: the web UI loads, and **System** shows `hcukOS v1.1.3-hc.beta3`
- [ ] LCD: splash, then the stock mining screen in hcukOS colours. Button 1 cycles the stock screens
- [ ] Hashing; the pool shows `hcukOS/1.1.3-hc.beta3 (NerdQX)` (if it lists agents) and accepts shares
- [ ] Leave it 10 min: the LCD keeps updating and the web UI stays responsive
- [ ] Pools page: no red banner. API `/api/v2/hc/status` → `safe.webUp: true`, `safe.displayUp: true`

## 2. Settings kept
- [ ] WiFi, pools and stats survived the USB "app + otadata + www" flash
- [ ] Saving the stock Settings page works, and the LCD/fan settings still apply

## 3. Multi-pool percentage mode
- [ ] Pools page: enable, set pools 1–3 to 50/30/20, Save, Restart. The web UI comes up before the pools connect
- [ ] The LCD settings screen cycles pool 1/2/3 with `50%` / `30%` / `20%`
- [ ] Over 30–60 min, the pool-side hashrates roughly match
- [ ] Turn pool 3 off: the share is spread over 1 and 2 (62/38)

## 4. Backups and redistribution
- [ ] Give pool 2 a backup (on) and break pool 2: after ~90 s it shows "On backup" (LCD `nn% BKP`)
- [ ] Turn the backup off, or break it: pool 2 shows Redistributed (LCD `REDIST`), and its share moves to the live pools
- [ ] Fix it: it is restored within the recheck interval (default 15 min, try 2 min)

## 5. Schedules (up to 8)
- [ ] A schedule with a different frequency/voltage and split applies at its start time and reverts afterwards

## 6. Best Shares, splash, recovery
- [ ] Best Shares 1D/1W/1M/1Y/All Time fill in
- [ ] Splash upload: 2 images, rotate → the next image on each boot. "Restore default" works
- [ ] Hold button 1 (not BOOT) 3 s at power-up → SAFE MODE (button). The LCD shows **stock NerdQX images** and the
      stock splash. Re-enable and save → normal theme after a restart

## 7. Old profiles
- [ ] If you had a beta2 profile with overflow ON: it now shows pool 1 = 100 % (or your old percentages). Set it again

## Logs worth sending back
Lines tagged `hc_guard` (boot count, display fault, start-up watchdog), `TDisplayS3` / `display`, `system`
("display init done (stack left …)"), `hc-stratum`, `hashchaser`, plus any backtrace (decode it with the .elf).
