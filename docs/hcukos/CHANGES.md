# hcukOS v1.1.3-hc.beta3 (NerdQX) — changes

hcukOS is a modified build of **NerdOS** (ESP-Miner-NerdQAxePlus) by **shufps** and contributors
(https://github.com/shufps/ESP-Miner-NerdQAxePlus), licensed under the GNU GPL v3. Please don't report hcukOS
issues to upstream. Base: upstream tag `v1.1.3-rc.1` + hcukOS beta1/beta2. ESP-IDF v5.3.6, `BOARD=NERDQX`.

**Version string:** `hcukOS v1.1.3-hc.beta3`. **Stratum user agent:** `hcukOS/1.1.3-hc.beta3 (NerdQX)`.

## beta2 field report: "web GUI lost, no restart; after a power-cycle no LCD and no web GUI"
**The image was fine.** It has a valid header, the same IDF and chip revision as stock, and it fits the 4 MB slot. The stock
`/api/system/OTA` endpoint is unchanged.

**Before the power-cycle:** the "success" reply had already switched the boot slot. The **stock rc.1** updater
then failed to restart, so the LCD kept the last stock frame. That is stock code; a power-cycle finishes it.

**After the power-cycle (the probable cause, from a code review, since no serial log was available):** beta2 started its new
redesigned LCD screens (4 extra screens, extra fonts, about 1.7 KB more stack) **inside the display init, on the 3.5 KB
main task, before WiFi and the web server**. The LCD backlight is switched off at the start of that init.
- A stack overflow there means a reset loop.
- An LVGL assert (which spins forever) means a permanent hang.
- Either way: no LCD, no web server and no mining.
- Nothing recovered it:
  - the boot-loop guard only acted when hcukOS multi-pool was configured, which it wasn't on a fresh install;
  - the task watchdog was 1 hour and only watched the stratum task.
- The "brief hashrate, then worker lost" on the pool fits stale pool-side averages from before the update.

**Secondary findings, also fixed:**
- the system task refreshed the new screens every 5 s on a 4 KB stack;
- a web "save settings" took the LCD lock, so a hung LCD could also hang the web server.

## Fixes in beta3
1. **Conservative LCD.** The redesigned screens are **removed**. beta3 runs the stock NerdOS screen code (the beta1
   driver, which ran on hardware) with the **recoloured hcukOS theme images**, the custom boot splash and the
   pool share / schedule labels on the settings screen.
2. **The display can never block WiFi, the web server or mining:**
   - The display is initialised in its own task (12 KB stack). Start-up waits at most 10 s, then carries on.
   - Every display call from other tasks (system task, web handlers) uses a 2 s try-lock and is skipped when
     the display is not up or the LVGL task hangs.
   - The splash wait is capped at 20 s.
   - The LVGL task creation is checked.
   - The UI message queue is created early, and posting to it is safe without a display.
3. **The web server starts on its own.** It still starts before the WiFi wait, is retried up to 3 times, and its
   start is reported to the guard.
4. **Watchdogs.**
   - **Task watchdog: 120 s** (was 3600 s).
     - The stratum task still feeds it during the first hour and while shares are answered, so the stock
       "no share response for 1 h, reboot" behaviour is unchanged.
     - The guard task feeds it every 2 s.
   - **Start-up watchdog** (in the guard task, which now starts right after NVS, before the board/display init):
     - web server not up within **90 s** → restart;
     - system task stalled for **300 s** → restart;
     - the LVGL task stalled for **60 s** → *display fault*. No restart; mining and web keep going, and the next boot
       uses the stock LCD theme.
   - **Display-init crash tracking:** if 2 boots in a row die during the display init, the display is skipped on 2 out
     of every 3 boots (no LCD, but web and mining run normally).
   - The boot counter is only cleared after 60 s of healthy running **with the web server up**.
5. **Safe mode, also on a fresh install.** 3 bad boots in a row (crash, watchdog or start-up hang) always enter
   safe mode. Safe mode means:
   - the **stock NerdQX LCD images** (unmodified upstream: boot, splash, mining, portal and settings screens; the
     BTC and global-stats screens keep the recoloured image because of the 4 MB app limit);
   - the **stock boot splash** (custom uploads are not read);
   - multi-pool manager and schedules off.

   Saving the Pools/Schedules page leaves safe mode (and the display fallback).
6. The best-share history load no longer uses 2 KB of the main task stack.

## Removed in beta3: locked + overflow mode (everything related)
- **Firmware:**
  - pool modes single and locked+overflow, the "Pool 1 lock" (TH/s), the overflow pool and the extra backup lists;
  - the auto lock from the stock hashrate;
  - the LCD "LOCKED"/"OVERFLOW" labels and `hcRole()`.
- **API:** `mode` (number), `overflowOn`, `lockGh`, `primary`, `overflow`, `primaryBackups`, `overflowBackups`,
  `lockedMode`, `pool1Permille`, `expectedStockGh`. `status.mode` / `hashchaser.mode` is now the string
  `"percentage"`.
- **Web:** the Overflow toggle, the lock and overflow fields, the "single pool" checkbox and the extra-backup checkboxes (Pools page and
  every schedule).
- **Migration:** saved beta1/beta2 profiles keep their percentages (if any) and the old keys are ignored. A profile
  without percentages becomes **pool 1 = 100 %**. Dedicated backups, pools 1–6, schedules and best shares are kept.

## What hcukOS beta3 does (kept from beta1/beta2)
- **6 pools, percentage split.** Per-pool on/off and %, always normalised to 100 (largest remainder). One pool at
  100 % = single pool.
- **A dedicated backup per pool** with its own on/off. Failover after 90 s without valid work.
- **Offline redistribution.** A pool whose pool and backup are both down is taken out and its share is spread
  proportionally over the live pools. It is rechecked every 15 min (1–240, settable) and its share is given back.
- **Up to 8 schedules** (UK time, days, start/end), each with frequency, core voltage and a pool % profile.
- **Best Shares:** 1 day / 1 week / 1 month / 1 year / all time, top list and daily bests.
- **Boot splash upload** (up to 5 images, fixed or rotate).
- **hcukOS brand theme** on the web UI and on the LCD (recoloured stock screens).
- **Safe mode / boot-loop guard / lock watchdog**, plus these ways to clear the settings:
  - button 1 held for 3 s at power-up;
  - the `/recovery` page;
  - Pools page → Reset;
  - `POST /api/v2/hc/recover`.

---

# Earlier: hcukOS v1.1.3-hc.beta2

hcukOS is a modified build of **NerdOS** (ESP-Miner-NerdQAxePlus) by **shufps** and contributors
(https://github.com/shufps/ESP-Miner-NerdQAxePlus), licensed under the GNU GPL v3. Please don't report hcukOS
issues to upstream. Base: upstream tag `v1.1.3-rc.1` + hcukOS beta1. ESP-IDF v5.3.6, `BOARD=NERDQX`.

**Version string:** `hcukOS v1.1.3-hc.beta2`. **Stratum user agent:** `hcukOS/1.1.3-hc.beta2 (NerdQX)`.

## Fixes for the beta1 field report ("no web UI, no LCD, nothing on the pool")
**Cause:** a lock-order deadlock (ABBA) between two mutexes. It could only happen with the multi-pool manager on.
- When a pool sends work (or disconnects), the stratum code holds the manager lock and then takes the job lock.
- The beta1 multi-pool manager did the reverse: it took the manager lock from inside the job task, which
  already holds the job lock.
- With two pools connected (locked + overflow), this happens within seconds of boot. Both tasks then waited
  forever. The task watchdog is set to 1 hour, so the miner hung instead of rebooting.
- The LCD task, the web server and the job task all wait on the same lock, which is why everything froze.
- It was reproduced on a PC with the exact beta1 lock order (`test/hcukos/test_lock_order.cpp`).

**Fixes in beta2:**
1. The job-path call (`selectAsicDiff`) no longer takes the manager lock, so the lock order is consistent everywhere.
2. **Start-up order.** The display, WiFi and web server now start before the multi-pool manager loads its pools.
   The heavy multi-pool start-up no longer runs on the small main-task stack.
3. **Boot-loop guard.** If 2 boots in a row end within 60 s (crash, watchdog or power loss), the 3rd boot
   switches the multi-pool manager off and boots stock-like. Schedules are not applied, so the stock pools are used. This is **SAFE MODE**, shown as a
   red banner on the Pools page, "SAFE MODE" on the LCD and `status.safe` in the API.
4. **Lock watchdog.** If the pool-manager lock stays busy for 2 minutes, the miner enters SAFE MODE and restarts
   by itself, instead of hanging.
5. **Ways to clear the multi-pool settings** (multi-pool off, base profile and schedules cleared; pools 1–6 kept):
   - hold **button 1 (GPIO14, the button that is not BOOT)** for 3 s while powering on;
   - `/recovery` page → "Reset hcukOS multi-pool + schedules";
   - Pools page → "Reset multi-pool settings (recovery)";
   - API: `POST /api/v2/hc/recover`.
   Saving the Pools or Schedules page again ends SAFE MODE.

## New in beta2
1. **Overflow ON/OFF toggle** (Pools page and every schedule profile):
   - **ON** = beta1 behaviour: Pool 1 locked to a fixed TH/s, and the rest overflows to Pool 2.
   - **OFF** = **percentage mode**: split the hashrate across pools 1–6 by percentage. Each pool has an on/off
     switch and a slider. The values always add up to 100 (largest-remainder rounding). It can be set per schedule.
2. **Dedicated backup per pool:**
   - Each of pools 1–6 has its own backup endpoint (host, port, user, password, TLS, on/off).
   - If a pool has no valid work for 90 s, it switches to its own backup. The LCD, API and UI show "On backup".
3. **Offline redistribution:**
   - If a pool and its backup are both down, its share is shared out across the live pools in proportion
     (status "Redistributed").
   - A pool on its backup, or offline, is re-checked every **15 min** (set on the Pools page, 1–240). Its share
     returns when it is reachable again.
   - The status is shown on the Pools page, in the API (`/api/v2/hc/status`, `/api/v2/hc/pools`) and on the LCD.
4. **Custom LCD splash images** (new **Splash** page):
   - Upload 1–5 images. The browser scales and crops them to 320×170.
   - Choose *Default*, *Rotate* (one image per boot) or *Fixed*. "Restore default" removes them all.
   - Images are stored in unused flash after the coredump partition (0xF30000–0xFB7000). The partition table is
     unchanged, and OTA updates never overwrite the images.
   - API: `GET /api/v2/hc/splash`, `POST /api/v2/hc/splash/<n>`, `/splash/<n>/delete`, `/splash/mode`, `/splash/reset`.
5. **HashChaserUK brand theme** (navy / orange / gold, taken from the HashChaserUK banner):
   - **Web UI:** a new default theme *hcukOS*. Gold replaces cyan and the orange highlights stay. The banner is in
     the header. Stock themes can still be selected under the theme menu.
   - **LCD:** the boot splash is the HashChaserUK banner and the stock NerdQX screens are recoloured in the same palette.
6. **Redesigned LCD screens** (new, drawn by the firmware rather than labels added to stock screens). They are
   shown after boot, and **button 1** cycles through them:
   1. **Home:** total hashrate (large), W · J/TH · shares, HashChaserUK logo, hashrate-split bar per pool, and
      chips for ASIC °C, VR °C, best (session) and IP.
   2. **Pools / schedule:** active schedule (or base settings), MHz · mV, mode / lock, and one row per pool
      (P#, LOCKED / OVERFLOW / nn % / BKP, name, TH/s, status: Online / Backup / Offline / Redist.).
   3. **Temps:** ASIC and VR temperatures with bars, fan %, power, MHz, mV, efficiency, hashrate, fan RPM,
      uptime and shares.
   4. **Best shares:** all time, 1 year, 1 month, 1 week and 1 day, with UK date/time and pool.
   5. Then the stock screens follow (mining dashboard → settings → BTC price → global stats) and it wraps back to
      Home.
   - New fonts are Orbitron and Rajdhani (SIL OFL 1.1).
   - The schedule name, or "SAFE MODE", is in the header of every screen.

## Not in beta2 / known limitations
- The custom splash is the **boot** splash only. There is no "idle screen" splash rotation yet.
- In percentage mode, each pool needs its own stratum connection (max 6). SV2 is still only used by the stock modes.
- Splits follow the measured hashrate, so they move with hashrate noise and average out over minutes.
- The GitHub "update" on the System page offers upstream releases, and installing one replaces hcukOS.

---

# beta1 (previous release, still included)

hcukOS is a modified build of **NerdOS** (ESP-Miner-NerdQAxePlus) by **shufps** and contributors
(https://github.com/shufps/ESP-Miner-NerdQAxePlus), which builds on ESP-Miner (Bitaxe/OSMU devs) and NerdAxe
(BitMaker). License: GNU GPL v3 (unchanged, see `LICENSE` in the source archive). Please don't report hcukOS
issues to upstream.

**Base:** upstream tag `v1.1.3-rc.1` (commit `b687ea6`, 24 Nov 2026, the latest code in the repo. Upstream is now
feature-frozen and nerd-os-rs is its successor). The repo has **no `v1.1.3-exit.1` tag or release**. rc.1 is the
newest v1.1.3 tag. Built with ESP-IDF v5.3.6 for `BOARD=NERDQX` (4× BM1370) using the same sdkconfig defaults as
the upstream CI. The upstream CA-bundle check passes.

**Version string:** `hcukOS v1.1.3-hc.beta1`. **Stratum user agent:** `hcukOS/1.1.3-hc.beta1 (NerdQX)`.

## New features
1. **6 pool slots** (name, host, port, worker/user, password, TLS, enabled).
   - Slot 1 = the stock primary pool and slot 2 = the stock fallback pool (same settings keys), so your current pools
     show up in slots 1–2 automatically and stay editable on the stock Settings page. Slots 3–6 are new.
   - REST: `GET/POST /api/v2/hc/pools`. Passwords are never returned by GET.
2. **hcukOS multi-pool manager** (opt-in: Pools page → "Enable", then restart):
   - *Single pool + backups*: stock-like. Pool 1 mines with an ordered list of backup slots.
   - *Pool 1 locked + Pool 2 overflow*: Pool 1 gets a fixed hashrate (the lock, in TH/s; 0 = auto = stock expected
     rate at the default frequency). Any measured hashrate above the lock goes to Pool 2. Jobs are dispatched
     with an error-diffusion split (Pool 1 share = lock ÷ measured hashrate), over two parallel stratum
     connections, using the upstream dual-pool job machinery.
   - Each pool has its own backup slots. After 90 s without valid work it moves to the next backup, and it
     retries its preferred slot every 30 min.
   - The stock `pool_mode` setting is not changed, so rolling back to stock firmware keeps working.
3. **Schedules** (up to 8): a name, weekdays, a start/end time in Europe/London (GMT/BST worked out in firmware,
   overnight windows supported), frequency, core voltage, and a pool profile (mode, lock, primary, overflow, backups).
   - Outside schedules, the base settings apply.
   - Frequency and voltage are a runtime-only override: they are never written over your Settings values, and
     they are clamped to the board's limits (max frequency/voltage options, eco voltage floor).
   - Schedule changes are held back while the board reports a fault (overheat/VR), and the stock thermal/VR
     protection stays in charge.
   - REST: `GET/POST /api/v2/hc/schedules`, `GET /api/v2/hc/status`.
4. **Best Shares**: best share difficulty for 1 day, 1 week, 1 month, 1 year and **All Time**, each with a time and
   pool, plus a top-10 all-time table and a best-per-day list for the last 31 days.
   - Stored in its own small NVS blob (about 1.9 KB). It is saved every 30 min if changed, and within 5 min of a
     new all-time best.
   - All Time is seeded from the stock best difficulty. It only resets on an explicit reset (Best Shares page or
     the stock "reset all-time stats").
   - REST: `GET /api/v2/hc/best`, `POST /api/v2/hc/best/reset`.
5. **Web UI**: new menu pages **Pools**, **Schedules** and **Best Shares** (navy/cyan/orange accents, working with all
   stock themes), plus an "About hcukOS" credit card on the System page. Every stock page is unchanged.
6. **LCD** (Settings/pool screen): shows `LOCKED` / `OVERFLOW` next to the pool number and the active schedule name
   in the title bar.
   - The existing dual-pool view already alternates Pool 1 and Pool 2 with each pool's share of the hashrate.
   - In single-pool mode the screen stays on Pool 1.

## Small changes to stock code (all additive)
- `StratumConfig::assign()`, plus a virtual `StratumManager::reloadConfig()` hook (the stock behaviour is unchanged).
- `Board`: a runtime frequency/voltage override that is off unless a schedule is active. `GET /api/v2/settings`
  reports the configured (base) values, so saving the stock Settings page never stores schedule values.
- HTTP: 3 extra URI handlers (`/api/v2/hc/*`), and `max_uri_handlers` raised from 50 to 56.
- `StratumManager::checkForBestDiff()` feeds the best-share history (RAM only on the hot path).

## Not in beta1 / known limitations
- Stratum V2 is not used in multi-pool mode (slots connect over SV1). Stock modes keep SV2.
- Schedules don't control fans (the stock fan/PID control stays in charge).
- No charts on Best Shares yet (cards and tables only), and no "net diff %" column.
- Rolling windows use hourly/daily/weekly buckets, so their edges are approximate.
- The split follows the *measured* hashrate, so it moves with hashrate noise. It averages out over minutes.
- Pool 2 is shown on the dashboard even in single-pool mode (as idle/disconnected).
- The System page's GitHub "update" offers upstream releases, and installing one replaces hcukOS.
