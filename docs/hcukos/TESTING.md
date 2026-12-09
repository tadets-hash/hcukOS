# hcukOS v2.0.0-alpha.4: test checklist (NerdQX "Tabit")

Already checked off-device: NerdQX, NerdQAxe++ and NerdOCTAXE-γ builds (sizes in CHANGES.md); partition table and bootloader
byte-identical to alpha.3; all unit tests (37 + 81 + 32 + 71 + beta5 212 + beta6 151 + beta6.1 129 + v2 102 + alpha2 53 +
alpha3 alert 94 + alpha3 cfg 398 + alpha3 reset 25 checks, NVS model 9); boot status line rendered in the LVGL simulator;
header and graphs rendered against a mock API at 1920 / 1440 / 1280 / 700 / 390 px (with full, empty, short, paused and
offline-pool data).

## 1. Update (web, from alpha.3)
- [ ] Legacy Update: `www.bin` first, then `esp-miner-NerdQX.bin`. System shows `hcukOS v2.0.0-alpha.4`.
- [ ] Nothing lost: pools (incl. the 3 DGB slots), backups, schedules, miner name, auto reboot (3 weeks), alerts/webhook,
      splash images and logos, Best Shares cards / Top list / Blocks Found. System → Storage: "raw flash", failures 0.
- [ ] Refresh the browser (Ctrl+F5) if the old dashboard still shows.

## 2. Boot screen (watch the LCD from power-on)
- [ ] Your splash shows, then stays up with a small line at the bottom: `Connecting to WiFi...` → `WiFi 192.168.50.x  Starting miner...`
      → `Connecting to pools...` → `Loading hcukOS screens...`.
- [ ] It then fades **straight into the hcukOS Stats screen**: no stock NerdQX screen (NERDQX logo / BD / Vi Vc A W) at any point.
- [ ] How long it took: open `http://<miner-ip>/api/v2/hc/status` → `status.lcd.builtAtS` (seconds after power-up;
      `miningAtS` = when mining started; the screens are built ~5 s after that). Or the log line `boot hold ended at N s (hcukOS screens)`.
      If it ever falls back to the stock screen (log `boot hold: hcukOS screens not ready in time`), send the first 3 minutes of log.
- [ ] **Buttons** on the hcukOS screens now work: button 1 steps Stats → Price → Logo → (Pool link) → Home → Pools → Temps → Best → …
      (in alpha.3 presses were ignored there). Rotation still runs when you leave it alone.
- [ ] Splash Images → Running LCD → untick "hcukOS LCD screens" → reboot: classic stock boot (splash, stock Connecting, stock
      mining screen). Tick it again → reboot → the new boot hold is back.
- [ ] (Optional) Safe Mode still shows the stock screens (3 bad boots, or `/recovery`).

## 3. Web header
- [ ] Desktop: HashChaserUK banner + `hcukOS` centred in the header like alpha.1; "Tabit" sits on the right next to the theme menu,
      not overlapping. Phone: as before.

## 4. Dashboard graphs
- [ ] Under the pool cards: **Hashrate graph  [Clock] [Classic]**, Clock selected.
- [ ] Clock: hours 00–23 round the edge (00 at the top, UK time), rings labelled in TH/s (2 / 4 / 6 / 8 TH/s for Tabit),
      orange line = last 24 h, grey band = 7-day average per hour ("7-day average (N days)"), dashed "now" line, current TH/s in the middle.
      Right after a reboot the 24 h line may be short or hourly-only (recent detail is kept in RAM); it fills in as the miner runs.
- [ ] Heartbeat: one row per pool in use with its name; spikes appear as shares are accepted (a few per pool per 5 min at ~7 TH/s
      and your pool difficulties); "N shares" on the right; an offline pool turns red with OFFLINE, a pool on its backup says BACKUP.
- [ ] Click **Classic** → the old chart with **1H / 3H / 24H / 7D** (no 30D). Reload the page → still Classic. Click Clock → Clock comes back.
- [ ] Classic chart: legend chips and the chosen range still work and are remembered.

## 5. Keep an eye on (24 h)
- [ ] Hashrate ≈ 7.29 TH/s, shares accepted, heap fine (`/api/v2/hc/mem`), no unexpected restarts (System uptime).
- [ ] The auto reboot (3 weeks) is untouched.
