# hcukOS v2.0.0-rc.2 (pre-release)

NerdQX (`BOARD=NERDQX`) and NerdQAxe++ rev 5.1 / 6.1 (`BOARD=NERDQAXEPLUS2`). Same partition table as rc.1. Updating keeps your pools, schedules and settings. Nothing is wiped and no defaults are written over saved settings.

> 💛 Until you add your own pools, this miner donates its hashrate: 50% to the [256 Foundation](https://www.256foundation.org/) and 50% to [Justice for Fury](https://x.com/justiceforfury).
> This applies only to a **fresh install or a factory reset** (blank settings): pool 1 is `pool.256foundation.org:3333` (backup `solo.ckpool.org:3333`) and pool 2 is `stratum.directpool.io:3333` to `bc1qjrgp…w6p84` (backup `public-pool.io:13333`), split 50/50.
> A banner on the Pools page and the dashboard shows while they are active and disappears once you set your own pools. Updating from rc.1 never changes saved pools.

## Changes
- **LCD**
  - The IP is back on the default STATS screen.
  - Split and share percentages show 2 decimals.
  - Pool names stay on one line.
  - **Possible Block!** (top priority) and **New All-Time Best** stay on the LCD until you dismiss them with the button or **Dismiss** in the web UI.
- **Header:** the logo is centred on the page.
- **Dashboard**
  - Percentages show 2 decimals.
  - The sub-line is bolder.
  - The block height links to an explorer: your Mempool URL from Settings → Misc if set, otherwise mempool.space. BCH, XEC and DGB use public explorers.
  - The Fans / VR / temps / ASIC and Power sections are restyled.
- **Pools**
  - The **Stratum settings** card moved here from Settings: keepalive, stock pool mode, and protocol / SV2 for pools 1 and 2. TLS, ESub and coinbase verification are still per pool in the table. No setting is lost.
  - New per-pool **Start diff** (`mining.suggest_difficulty`). Empty means the Settings value.
  - New donation banner.
- **Swarm**
  - Choose a **Table** (default), **Cards** (your own groups) or **Pool Swarms** (a star map with one constellation per pool) view.
  - The view, the list and the groups are saved on the miner and included in the settings backup. An existing browser list is moved over automatically.
  - The page scans automatically when the list is empty.
- **Settings**
  - New **Update source** dropdown: hcukOS (default) or upstream NerdOS.
  - The **Include pre-releases** toggle is on by default on pre-release firmware.
  - Only releases with a file for this board are listed.
- **Settings / Alerts / Security / System:** hcukOS styling (styling only).
- **Networking:** `mining.suggest_difficulty` is now sent per pool. Unchanged from rc.1: WIFI_PS_NONE, TCP_NODELAY, jittered 1–5 s reconnect and a stale-job flush on clean_jobs.
