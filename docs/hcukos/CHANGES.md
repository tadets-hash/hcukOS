# hcukOS v1.1.3-hc.beta1 (NerdQX) — changes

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
