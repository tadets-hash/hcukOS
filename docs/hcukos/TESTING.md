# hcukOS beta1 — hardware test checklist (NerdQX)

All of this compiles and the pure logic is unit-tested on a PC (UK time/BST, schedule windows, split maths,
best-share windows: 43/43 checks pass). **Nothing has run on a real miner yet.** Test in this order and stop at the
first failure (roll back per FLASHING.md).

## 1. Stock behaviour after the OTA update (multi-pool OFF)
- [ ] Boots and the System page shows `hcukOS v1.1.3-hc.beta1`, with the "About hcukOS" card
- [ ] Same hashrate, temperatures and power as before, and shares are accepted on your pool
- [ ] The pool sees the agent `hcukOS/1.1.3-hc.beta1 (NerdQX)` (if it shows agents)
- [ ] Settings page saves still work (change something harmless, save, reload)
- [ ] Dashboard, LCD screens, fallback pool and any other stock features you use still work

## 2. Pools page
- [ ] Slots 1/2 show your current primary/fallback pools
- [ ] Fill slot 3 (e.g. a backup), save, reload: the values stick and the password field shows "unchanged"
- [ ] Enable the multi-pool manager → Save → Restart now. After boot the Pools page live card shows the split bar

## 3. Single pool + backups (base profile, mode = Single)
- [ ] Mines on slot 1, and the LCD pool screen stays on pool 1
- [ ] Break slot 1 (wrong port), save → after ~90 s the log shows "failing over" and mining continues on the backup
- [ ] Fix slot 1 → it goes back to slot 1 within 30 min (or straight away after a save)

## 4. Locked + overflow (the main feature)
- [ ] Base profile mode "Pool 1 locked + Pool 2 overflow". Set the lock below your current rate (e.g. 60 %). Save
- [ ] Both pools connect. The Pools page split ≈ lock / measured hashrate. The LCD shows LOCKED / OVERFLOW
- [ ] Over 30–60 min, each pool's reported hashrate roughly matches the split (pool-side stats)
- [ ] Lock above the current hashrate → Pool 2 gets ~0 and everything goes to Pool 1
- [ ] Rejected-share rate on both pools is similar to stock dual-pool mode

## 5. Schedules
- [ ] Create a schedule starting in 2 minutes (today's weekday) with a modest frequency bump (e.g. +25 MHz) and the
      locked + overflow profile. Within ~15 s of the start: the active schedule shows, MHz/mV change, and pools switch
- [ ] When it ends, it goes back to the Settings frequency/voltage and the base profile
- [ ] The stock Settings page still shows your base frequency/voltage while a schedule runs
- [ ] An overnight window (e.g. 22:00–07:00) behaves as expected. Displayed times match UK local time
- [ ] Keep an eye on temperatures. The overheat shutdown must still trigger as on stock (don't provoke it on purpose)

## 6. Best Shares
- [ ] Cards fill in after a few minutes (1D/1W/1M/1Y/All Time). All Time ≥ the stock "best difficulty"
- [ ] Wait >5 min after a new all-time best, reboot → All Time and its time are kept
- [ ] Wait >30 min, reboot → day/week windows are kept
- [ ] Reset button (OTP if enabled) clears everything

## 7. Rollback rehearsal (optional but recommended)
- [ ] OTA the upstream rc.1 files → the miner mines on slots 1/2 in your stock pool mode

## Logs worth sending back if anything misbehaves
Serial/USB log, or the web log viewer: lines tagged `hc-stratum`, `hashchaser`, `hc_config`, `http_hc`, plus any
crash backtrace. Decode it with `hcukOS-v1.1.3-hc.beta1-NERDQX.elf`.
