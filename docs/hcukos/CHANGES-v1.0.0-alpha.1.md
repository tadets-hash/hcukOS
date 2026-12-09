# hcukOS v1.0.0-alpha.1 (NerdQX): changes

Fix: **pool Name labels** (and the new Coin setting) now survive a restart.

- Root cause: settings live in one `json_cfg` blob in the 24 KB NVS partition. After the move to that blob, the old per-key copies in the `main` namespace were never deleted. That leftover data, plus Best Shares / history / splash bookkeeping, could leave too little room for a larger blob. A failed `nvs_set_blob` is only logged; the values stay in RAM, so the Pools page looks saved until the miner reboots and reloads the last successful blob (without the new names).
- Also: `Config::flush()` only woke a background task (100 ms batch). A restart could theoretically happen before the write finished. Saves on the Pools page now wait until the flash write completes, and a restart waits for a pending flush. If the write fails, Save shows an error instead of "Saved".
- On boot, leftover individual keys in `main` are erased once `json_cfg` is known to be present, freeing space. Key names such as `hc_s1_name` are 10 characters (under the 15-character NVS limit). The Coin dropdown is saved in `hc_s<n>_coin` and is included in the same fix.

- **Best Shares chart:** the orange 31-day bar graph now has a clear title ("Best share each day"), a one-line explanation, a y-axis labelled **Difficulty** with units (e.g. 5M, 10M), dated x-axis ticks (Europe/London), a legend (daily best / highest day / no share), and a hover tooltip with difficulty, time, worker and pool. Bars cover the last 31 calendar days (empty days are shown). The plot is 176 px high, not a full-width hero chart.

- **LCD Home logo:** uploading a custom logo reported "saved" in the web UI, but the LCD logo box never changed (including after a reboot). Root cause: the Home box preferred the splash "logo tile" slideshow whenever any splash images were stored (that option is on by default). The upload itself could succeed and stay in flash, but the running Home screen kept showing the thumbs — or the HashChaserUK default if those were what you already saw. A custom Home logo now always wins in that box; the logo-tile slideshow is used only when the Home logo is still the default. The upload also read-back-checks the stored bytes (CRC plus a header check) and returns a real error if the flash write did not stick. The web UI only says "saved" after that check, and re-reads the stored image to confirm it matches.

- **Web header logo:** uses the same flash write/verify path. The header upload that already worked is unchanged in the web UI (it still reloads the banner from the miner after a successful save). A failure now shows the flash error instead of a generic "save failed".

- **Factory-reset image:** the usual factory bin ended at `0xF12000`, so it wiped NVS (WiFi / pools) but left splash images and both logos in place. The factory-reset package is a single image flashed at `0x0` that also blanks `0xF30000`–`0xFC4000` (splash slots, LCD Home logo at `0xFB7000`, web header logo at `0xFBC000`). See `FLASHING-FACTORY.md`. Those areas are now declared as the `hc_media` data partition.

Base: hcukOS v1.1.3-hc.beta6 (the beta6.1 fixes). Version string: `hcukOS v1.0.0-alpha.1`. Branch `hashchaser-v1.0.0-alpha.1`. Tag `hcukos-v1.0.0-alpha.1`. This is the first public alpha of hcukOS; it is built from the NerdOS / ESP-Miner-NerdQAxePlus v1.1.3-rc.1 line, not a downgrade from beta6.

---

# hcukOS v1.1.3-hc.beta6 (NerdQX): changes

hcukOS is a modified build of **NerdOS** (ESP-Miner-NerdQAxePlus) by **shufps** and contributors
(https://github.com/shufps/ESP-Miner-NerdQAxePlus), licensed under the GNU GPL v3. Please don't report hcukOS
issues to upstream.

- **Base:** upstream tag `v1.1.3-rc.1` + hcukOS beta1–beta5 (beta5 = commit `3bba415a`).
- **Toolchain:** ESP-IDF v5.3.6, `BOARD=NERDQX`. Powered by IxTech.
- **Version string:** `hcukOS v1.1.3-hc.beta6`.
- **Git:** branch `hashchaser-beta6`, tag `hcukos-v1.1.3-hc.beta6`.

The beta4/5 safety design is unchanged: display in its own task, task watchdog 120 s, web-up guard 90 s, safe mode after
3 bad boots, lwIP socket fix, multi-pool logic. Everything new fails closed (no logo or no PSRAM means the default).

## 1. Coin ticker per pool (auto-detected, manual override)
- **Pools page:** a new **Coin** column with a dropdown per pool: `Auto` (default), `BTC`, `BCH`, `XEC`, `DGB`, `LCC`, `PPC`, `NMC`, `AUR`.
  "now: …" shows what is in use. Stored per pool (`hc_s<n>_coin`), part of the settings backup.
- **Auto detection** (the firmware refreshes it every 5 s, from the pool config and the decoded coinbase of its current job), first match wins:
  1. **manual** choice;
  2. **pool name or host** words: `btc`/`bitcoin`, `bch`/`bitcoincash`, `xec`/`ecash`, `dgb`/`digibyte`, `lcc`/`litecoincash`, `ppc`/`peercoin`, `nmc`/`namecoin`, `aur`/`auroracoin` (whole words, so "laurel" is not AUR);
  3. **address in the Worker/User string:** `bitcoincash:` → BCH, `ecash:` → XEC, bech32 `bc1` BTC, `dgb1` DGB, `lcc1` LCC, `pc1` PPC, `nc1` NMC; base58 first letter `D` DGB, `C` LCC, `P` PPC, `M`/`N` NMC, `A` AUR (34-character address only);
  4. **chain data:** block height ≥ 3,000,000 → DGB (nothing else is that tall); a segwit payout or witness commitment (`aa21a9ed`) with a reward between the Bitcoin subsidy for that height and subsidy + 10 coins, and a height that fits Bitcoin's height today (clock synced) → BTC;
  5. otherwise **`?`**: for example a legacy-only coinbase (BTC, BCH, XEC and NMC look identical), or a pool that has not sent a job yet. Pick the coin by hand.
- **Block template card:** every P1–P6 tab shows its own ticker; the reward, payout and OP_RETURN amounts use that coin's unit (BTC/BCH/DGB/LCC/NMC/AUR 10⁻⁸, PPC 10⁻⁶, XEC 10⁻²).
- **Odds card:** per-pool odds use that pool's own network difficulty (from the job's nbits) and show its ticker. "Any pool" = the chance that at least one pool finds a block.
- **Alerts** (LCD / web / webhook) carry the pool's ticker instead of a fixed "BTC".
- **Limit:** XEC, LCC, PPC, NMC and AUR can only be recognised from the pool name, host or address (see 2–3): their coinbase data alone is not distinctive. Those pools show `?` until you set the coin.

## 2. Best Shares reset keeps All Time
- **Reset best-share history** now clears the day/week/month/year windows and the Top Shares table, and **keeps the All Time best**.
- New **Reset all-time best** button with its own confirmation (and OTP). It also clears the stock best difficulty, which would otherwise bring the old value back at the next boot.
- The stock "reset all-time stats" on the dashboard still clears everything, including the history.
- API: `POST /api/v2/hc/best/reset` (history, keeps all-time) and `POST /api/v2/hc/best/reset-alltime`.

## 3. Splash Images: "Apply to running screen"
- Every stored image has an **Apply to running screen** button: the miner reloads the images and shows that image on the Image screen and in the logo box immediately, without a reboot or a screen switch.
- Uploads and deletes already refreshed the running LCD in beta4/5; Apply forces it and picks the image.
- API: `POST /api/v2/hc/splash/apply?slot=N`.

## 4. LCD Home logo (the logo box on the Home screen)
- Splash Images → **LCD Home logo**: choose a PNG/JPG/BMP/WebP. The browser scales it to **104×76** (fits the logo box) and shows the exact preview; **Upload & apply** shows it on the running LCD within a few seconds, saves it, and **Reset** brings back the HashChaserUK logo.
- Stored in the flash tail after the splash images (0xFB7000, 20 KB); OTA, restarts and the settings backup do not touch it; two PSRAM buffers (2 × 15.8 KB) are used so a swap never shows a half-drawn image.
- If splash images are on and "show my images in the logo tile" is ticked, they rotate in the box as before; the Home logo is what shows otherwise.
- **Safe mode:** the hcukOS screens are never built in safe mode (beta3/4 safety design), so the safe-mode LCD is the stock theme, which has no logo box. The custom logo shows again when the hcukOS screens are back.
- API: `POST /api/v2/hc/logo/home` (raw 15,808 bytes RGB565), `…/logo/home/reset`, `GET …/logo/home.raw`.

## 5. Custom web header logo
- Settings → **Custom header logo**: any picture; the browser scales it (≈ 96 px high, max 600 px wide) to a PNG, WebP or JPEG of at most 30,000 bytes. It replaces the HashChaserUK banner in the top bar (preview shown, applied at once); **Reset** restores the default.
- Stored on the device (0xFBC000, 32 KB), served from `/api/v2/hc/logo/header` with `nosniff`. Only PNG/JPEG/WebP/GIF are accepted (checked by content type and magic bytes). No SVG.
- The hcukOS · IxTech · NerdOS credits in the footer and on the System page are unchanged.

## 6. Pools page hints
- **Name** is only a local label (LCD, dashboard, alerts); the hint under the table says so.
- A warning appears when two **enabled** pools on the same host (case-insensitive, `stratum+tcp://` ignored) use the identical Worker/User string; it suggests distinct suffixes such as `<address>.worker_p1` / `.worker_p6`.

## Fixes / small changes
- `idf.py` version strings, user agent (`hcukOS/1.1.3-hc.beta6 (NerdQX)`) and System page say beta6.
- New host tests `test_hc_beta6.cpp` (151 checks): coin detection on the real mainnet coinbases, hints, address prefixes, units, subsidy/height, reset semantics.

---

# Earlier betas

# hcukOS v1.1.3-hc.beta5 (NerdQX): changes

hcukOS is a modified build of **NerdOS** (ESP-Miner-NerdQAxePlus) by **shufps** and contributors
(https://github.com/shufps/ESP-Miner-NerdQAxePlus), licensed under the GNU GPL v3. Please don't report hcukOS
issues to upstream.

- **Base:** upstream tag `v1.1.3-rc.1` + hcukOS beta1–beta4.
- **Toolchain:** ESP-IDF v5.3.6, `BOARD=NERDQX`. Powered by IxTech.
- **Version string:** `hcukOS v1.1.3-hc.beta5`.
- **Git:** branch `hashchaser-beta5`, tag `hcukos-v1.1.3-hc.beta5` (55 files changed vs beta4, +4022 / −98).

The beta4 safety design is unchanged:
- display in its own task with timeouts;
- task watchdog 120 s and the 90 s web-up guard;
- safe mode after 3 bad boots;
- lwIP socket fix;
- multi-pool logic (split, backups, redistribution, restore, schedules).

All new work is optional, and if it fails it fails closed: no PSRAM means no chart history, and an alert overlay that can't be built means no LCD alert. Mining is unaffected.

## 1. Dashboard: approved layout D2
- **Top row:** total hashrate plus the split bar.
- **Pools:** 6 pool cards in one row (3 or 2 columns on narrower screens). Each card's foot shows **uptime** and best.
- **Nerd\* Chart** (new, `hc-chart`):
  - ranges 1H / 3H / 24H / 7D;
  - lines for total, P1–P6, ASIC °C and VR °C, plus reject markers;
  - legend chips switch lines on and off. Chip and range choices are **saved on the device** (NVS, `/api/v2/hc/ui`; only changed values are written, debounced 1.2 s);
  - gaps are shown as breaks;
  - hover tooltip.
- **Middle row:** Status | **Block template** (P1–P6 tabs) | **Fans**:
  - Fans shows ASIC and voltage-regulator fan rpm and %, plus VR external and internal temperature;
  - Status replaces the stock chart row while multi-pool is on.
- **History storage:**
  - PSRAM fast ring (10 s × 24 h, 207 KB) and 10-minute ring (7 days, 24 KB);
  - hourly ring in NVS (2.4 KB, written at most once an hour), so the 7D view survives a reboot.
- **Per-pool hashrate** in the chart is estimated as total × the effective share of that pool. The ASIC is shared, so there is no measured per-pool rate.

## 2. Alerts: POSSIBLE BLOCK! and NEW BEST (never "Block Found")
- **POSSIBLE BLOCK!** fires when share difficulty ≥ network difficulty. The text says "check pool to confirm".
- **NEW BEST** fires for a new all-time best, or a new 24 h best (Alerts page: off / all-time only / all-time + 24 h).
- **LCD:**
  - full-screen overlay (previews/b5-lcd-*.png);
  - any button closes it;
  - POSSIBLE BLOCK! auto-closes after 30 min, NEW BEST after 2 min;
  - POSSIBLE BLOCK! wakes the LCD in quiet hours (option "wake on possible block", on by default); NEW BEST does not.
- **Web:** toast on every page. NEW BEST auto-closes after 30 s; POSSIBLE BLOCK! stays until closed. Only alerts ≤ 10 min old show after a page load.
- **Webhook (optional):** Discord webhook URL or Telegram `https://api.telegram.org/bot<token>/sendMessage?chat_id=<id>`.
  - Sent from its own low-priority task, with the TLS certificate bundle.
  - The URL is masked in the API.
  - "Test" sends a test alert to LCD, web and webhook.
- **Stock changes:** the stock "found block" overlay is suppressed. The stock Discord and display texts say "Possible block" (en.json only).
- **No wallet anywhere:** alerts show the worker part of the username, the pool name, coin (BTC), time and uptime.

## 3. Best Shares page
- phil31's credit has a **GitHub** button (System page).
- Period cards are renamed **Last 24 hours / Last 7 days / Last 30 days / Last 365 days / All time**. The cards show uptime.
- **Top Shares:** new **Uptime** column; Pool is kept.
- **Best share per day:** Time / Difficulty / Worker / **Uptime**. The pool moved to the row tooltip.
- **Export CSV:** date, difficulty, worker, pool, uptime. Never wallets.
- **Odds card:** chance per day and per year (plus the expected time) of a share ≥ network difficulty, per pool and for all pools (Poisson, from effective hashrate).
- **Per-pool stats:** accepted/rejected, best, connection uptime (pool cards and the API).
- **Storage:** Best Shares now uses a v2 record (24 bytes, adds uptime). v1 data is migrated, with uptime shown as "—".

## 4. Block template card
- Decoded from the stratum `coinb1`/`coinb2` (no extra pool traffic).
- Shows:
  - height (BIP34);
  - coinbase tag (printable runs ≥ 5 characters);
  - payout address (largest non-OP_RETURN output, shortened in the API);
  - total reward in BTC;
  - number of outputs;
  - OP_RETURN outputs.
- Address formats: P2PKH, P2SH, P2WPKH, P2WSH, P2TR, bare P2PK and OP_RETURN.
- Malformed or truncated data shows "no template". It never crashes.

## 5. Quiet hours (Schedules page)
- A start and end time plus the days of the week. The LCD backlight goes off (the NerdQX has no status LEDs).
- A button press shows the LCD for 30 s.
- Mining is not affected.

## 6. Settings backup / restore (System page)
- **Download:** a JSON file (POST + OTP).
- **Restore:**
  - validated, ≤ 16 KB;
  - then a restart notice.
- **Excluded from both:** the OTP secret and state (`otp_*`), boot/safe-mode counters, self-test and best-diff stats. A restore can never turn OTP off.
- The file **does** contain WiFi and pool passwords and the webhook URL. Treat it as private user data.

## 7. API (all under `/api/v2/hc/`)
- New GET: `templates`, `alerts?since=`, `history?range=1h|3h|24h|7d`, `ui`, `quiet`, `mem`.
- New POST: `alerts`, `alerts/test`, `quiet`, `backup`, `restore`, `ui`.
- All POSTs need OTP (if enabled), except `ui` (chart chips only).

## 8. Fixes found during verification
- **LCD alert labels rendered as "..."** (LVGL `LONG_DOT` on a label not laid out yet). Now fixed-size single-line labels with `LONG_CLIP`. Long pool and worker names are shortened with "..".
- **Alert sequence:** the web could skip an alert whose pool and worker names weren't resolved yet. Fixed.
- **Backup/restore:** could have included or overwritten the OTP secret. Excluded now.
- **Chip toggles:** asked for OTP and wrote NVS on every click. Fixed (OTP-free `ui`, write on change only).

(beta4 and earlier: see CHANGES-beta4.md)
