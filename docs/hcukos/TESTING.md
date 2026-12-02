# hcukOS beta2 — hardware test checklist (NerdQX)

Everything compiles, and the pure logic is unit-tested on a PC:
- `test_hc_core` 43/43;
- `test_hc_beta2` 81/81 (percentage split, redistribution, backups, recheck, boot guard, lock watchdog);
- `test_lock_order` reproduces the beta1 deadlock and shows the fixed order is deadlock-free.

The new LCD screens were rendered on a PC with the firmware's own LVGL code (`tools/hcukos/lcd-sim`).
**beta2 has not run on a real miner yet.** Test in this order and stop at the first failure (roll back per
FLASHING.md).

## 0. Branding (what was missing in beta1)
- [ ] The web UI opens in the navy/gold/orange **hcukOS** theme with the HashChaserUK banner in the header
- [ ] LCD boot: the HashChaserUK splash, then the new **Home** screen (big TH/s, logo, split bar, chips)
- [ ] Button 1 cycles Home → Pools → Temps → Best → stock mining → settings → BTC → global stats → Home
- [ ] Colours on the LCD look right (gold/orange on navy, not green/purple). If they are wrong, send a photo
- [ ] Both buttons held = power-off still works. Button 2 = LED control as on stock

## 1. Stock behaviour after the OTA update (multi-pool OFF)
- [ ] The System page shows `hcukOS v1.1.3-hc.beta2`. The pool sees `hcukOS/1.1.3-hc.beta2 (NerdQX)` if it shows agents
- [ ] Same hashrate, temperatures and power as stock, and shares are accepted
- [ ] Saving the stock Settings page still works
- [ ] LCD Pools screen: one row "P1 FALLBACK <pool>" (or two rows in stock dual-pool mode)

## 2. The beta1 failure case (main regression test)
- [ ] Pools page: enable, **Overflow ON** (locked + overflow), edit pools/wallets, Save, Restart
- [ ] The LCD and web UI come up **before** the pools connect, and both pools then get shares
- [ ] Leave it running for 30 min: no hang, the LCD keeps updating, and the web UI stays responsive
- [ ] Restart 3 more times: it never hangs, and the Pools page has no SAFE MODE banner

## 3. Recovery paths
- [ ] Hold button 1 (not BOOT) for 3 s at power-up. The log shows the recovery, the Pools page shows SAFE MODE
      (button), multi-pool is off, and pools 1–6 are still filled in
- [ ] `/recovery` page → "Reset hcukOS multi-pool + schedules" → restart → SAFE MODE (api)
- [ ] Re-enable multi-pool and save. The SAFE MODE banner goes, and after a restart multi-pool runs again
- [ ] (Optional) Boot-loop guard: with multi-pool on, power-cycle twice within ~30 s of boot → the 3rd boot is SAFE MODE (bootloop)

## 4. Percentage mode (Overflow OFF)
- [ ] Enable 3 pools at 50/30/20 and save. The sliders always add up to 100. The LCD Home split bar and Pools rows
      show 50 % / 30 % / 20 %
- [ ] Over 30–60 min, pool-side hashrates roughly match the percentages
- [ ] Set a different split in a schedule. It applies when the schedule starts and reverts afterwards

## 5. Dedicated backups and offline redistribution
- [ ] Give pool 2 a backup and break pool 2 (wrong port). After ~90 s its status is "On backup" (LCD: "Backup",
      role "nn% BKP"), and its share goes to the backup
- [ ] Break the backup too: pool 2 becomes "Offline"/"Redistributed" and its share moves to the live pools (status
      badge on the Pools page, LCD "Redist.")
- [ ] Fix pool 2: it comes back within the recheck interval (default 15 min, try 2 min for the test)

## 6. Splash images
- [ ] Splash page: upload 2 images, mode Rotate. Each reboot shows the next image
- [ ] Mode Fixed shows the chosen image. "Restore default" goes back to the HashChaserUK splash
- [ ] An OTA update (web UI) keeps the uploaded images

## 7. LCD screens
- [ ] Temps: ASIC/VR match the dashboard. Fan %, W, MHz and mV are right
- [ ] Best: values and UK times match the Best Shares page, with the correct pool names
- [ ] The active schedule name shows in the LCD header while a schedule runs

## 8. Still from beta1: schedules, Best Shares and rollback (see the beta1 checklist sections 5–7)

## Logs worth sending back
Serial/USB log, or the web log viewer: lines tagged `hc-stratum`, `hashchaser`, `hc_guard`, `hc_config`, `http_hc`,
`hc_splash`, plus any crash backtrace. Decode it with `hcukOS-v1.1.3-hc.beta2-NERDQX.elf`.
