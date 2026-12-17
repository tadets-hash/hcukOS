# hcukOS v2.0.0 (17 December 2026)

hcukOS is a modified version of shufps/ESP-Miner-NerdQAxePlus (NerdOS) v1.1.3-rc.1, licensed under the GNU GPL v3,
modified by HashChaserUK from 2 December 2026. Source: tag `v2.0.0` of https://github.com/tadets-hash/hcukOS.

v2.0.0 = v2.0.0-rc.4 plus:
- HashChaserUK board-labelled boot splash for the NerdQX and the NerdQAxe++ (`initscreen2`, baked with `tools/hcukos/bake_splash.py`).
- Swarm refresh: at most 4 miners polled at a time, one retry, a miner only shows offline after 3 failed refreshes in a row
  (fixes miners disagreeing about which peers are online); miners added during a refresh are kept.
- Pool Swarms: smaller pool-host title (9.5 px).
- Version string `hcukOS v2.0.0`.

Earlier notes follow.

# hcukOS v2.0.0-alpha.4: changes

Branch `hashchaser-v2.0.0-alpha.1` on top of v2.0.0-alpha.3 (notes: `CHANGES-v2.0.0-alpha.3.md`).
Version string `hcukOS v2.0.0-alpha.4`. Targets: NerdQX and NerdQAxe++ (`BOARD=NERDQAXEPLUS2`, untested on hardware).
**Unchanged:** partition table and bootloader (byte-identical to alpha.3), the A/B raw-flash settings store (0xFCC000 – 0xFDC000),
every settings key and format, best-share / long history formats, splash and logo storage, the web (Legacy) update path and
Stratum V2. A web update from alpha.3 keeps every setting.

alpha.3 field test on Tabit: settings survive reboots, 7.29 TH/s, shares accepted, heap fine. Reported: after a reboot the custom
splash was followed by the stock NerdQX screen for minutes before the hcukOS screens; the header banner logo had slid left with
"Tabit" in the middle; 30D chart range not wanted.

## 1. Boot screen: splash → hcukOS screens, no stock screen in between
Why the stock screen stayed up so long (alpha.3):
- The hcukOS screens were only built from the **stock mining screen**, 15 s after mining started (`lcdAppReady`).
- The switch to them was tried **once**, at the moment they were built, and skipped if a screen animation or overlay was
  running at that instant. The hcukOS screens never cleared the "screen animation running" flag either. When that one try was
  skipped, the stock screen stayed until a button press got you to the hcukOS screens (Mining → … → Global stats → Stats).
  This matches the log, which shows `enter hcukOS screen 17` (Stats) at 187 s.

alpha.4:
- **Boot hold.** When the hcukOS screens are expected, your boot splash stays on screen with a small status line at the bottom:
  `Connecting to WiFi...` → `WiFi 192.168.x.x  Starting miner...` → `... Connecting to pools...` → `Loading hcukOS screens...`.
  The splash then fades straight into the hcukOS **Stats** screen. Splash2 (the stock "Connecting..." screen) and the stock mining
  screen are not shown.
- The screens are built as soon as the web server is up and mining has run for **5 s** (was 15 s). The uploaded running-LCD
  images still load from 15 s, as before.
- If the screens were built while a stock screen was up (after a timeout, or the setup portal), the switch is now **retried**
  until it works. It waits while you are using the buttons (15 s), and it happens only once per boot.
- The hcukOS screens now clear the "animation running" flag, as the stock screens do. Before this, **button presses on the hcukOS
  screens were dropped**, so the buttons now step through them as designed.
- Unchanged stock behaviour, with no boot hold, in these cases: **Safe Mode**, display fault, "hcukOS LCD screens" unticked,
  a failed screen build on an earlier boot (crash markers), CAN slave, and the small-stack display fallback.
- Safety nets: the hold gives way to the stock mining screen if the hcukOS screens are not ready 120 s after WiFi is up, or
  240 s after power-up. A screen build that fails also ends the hold.
- The WiFi setup portal appears from 25 s after power-up instead of ~8 s (it only shows when there is no WiFi). An identify
  blink or OTP QR still takes over the screen at once.
- Diagnostics (additive): `status.lcd.miningAtS` and `status.lcd.builtAtS` (seconds after power-up) in `/api/v2/hc/status` (also in `/api/v2/hc/splash`). Log lines:
  `boot hold: ...`, `boot hold ended at N s (...)` and `hcukOS screens built in N ms`.

## 2. Web header: banner logo back in the middle
- alpha.2 gave the miner name an equal flexible share of the header (`flex: 1 1 0`). That pushed the banner left and put the name
  in the centre, and alpha.3 had the same layout.
- The miner name now only takes the width it needs, up to 16 rem with an ellipsis, between the banner and the theme menu. The
  banner and `hcukOS` sit centred as in alpha.1. Checked at 1920, 1440, 1280 and 700 px. Below 520 px the name and banner are
  hidden, as before.

## 3. Dashboard hashrate graphs (approved mockups 3 and 4)
- A **Clock / Classic** switch above the graph. The choice is saved in this browser (localStorage `hcGraphView`); Clock is the default.
- **Clock:** a 24-hour radial clock. 00 is at the top and it runs clockwise in UK time. The orange line and fill show the last
  24 h of total hashrate (`/api/v2/hc/history?range=24h`). The grey band is the **7-day average for each hour of day**
  (`range=7d`), with the legend saying how many days it covers. The rings are labelled in **TH/s** (e.g. 2 / 4 / 6 / 8 TH/s,
  or GH/s on small miners). A dashed "now" line, the current hashrate in the centre and the peak are shown too. A pause slot or
  outage shows as a wedge. With no history it says "collecting data…" and draws no scale; short history draws what exists.
- **Heartbeat** (under the clock): one row per pool in use. Each accepted share is a spike over the last 5 min, with BACKUP or
  OFFLINE (red line) tags. It uses the accepted-share counters that the dashboard already polls every 5 s (`/api/v2/hc/status`),
  so it is live from when the page is opened and shares land within a 5 s step.
- **Classic** is the unchanged chart (1H / 3H / 24H / 7D, legend chips and range saved on the device).
- No new firmware data or API; everything is read-only from existing endpoints.

## 4. 30D chart range removed
- At the owner's request the **30D** button is gone from the classic chart, along with its date axis and per-pool hiding code.
  The 1H / 3H / 24H / 7D behaviour is exactly as before the 30D change.
- The firmware's hourly history and `range=30d` are untouched and unused, so the data stays and is harmless. A saved "30d"
  choice falls back to 1H.
- This also removes the 30-day temperature view (v2 item 8), which lived in that range.

## Sizes
| | alpha.3 | alpha.4 | partition |
|---|---|---|---|
| NerdQX app | 4,075,136 | 4,077,664 | 4,194,304 (116 KB free) |
| NerdQAxe++ app | 3,582,208 | 3,584,784 | 4,194,304 |
| www.bin (image) | 3 MB | 3 MB (2.67 MB of files) | 3 MB |
