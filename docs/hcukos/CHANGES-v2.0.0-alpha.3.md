# hcukOS v2.0.0-alpha.3: changes

Branch `hashchaser-v2.0.0-alpha.1` on top of v2.0.0-alpha.2 (notes: `CHANGES-v2.0.0-alpha.2.md`).
Version string `hcukOS v2.0.0-alpha.3`. Targets: NerdQX and NerdQAxe++ (`BOARD=NERDQAXEPLUS2`, untested on hardware).
**The partition table is unchanged**, so a web/OTA update from alpha.2 keeps every setting (see "Does my configuration survive?").

Reported on alpha.2 (Tabit, 6 pools + 6 backups, 3 DGB + 3 AUR): saving Pools showed the red toast
"could not write settings to flash (NVS may be full)"; after a reboot the three edited DGB slots were gone and ran 100 % on their
backups; a real AUR block (9 Dec 03:52, P6 fenixpool, 49.1 M share) was recorded correctly but the push channel got nothing.

## 1. NVS full: root cause
- All settings are **one JSON document stored as one NVS blob** (`main/json_cfg`) in the 24 KB `nvs` partition (6 sectors, 756 entries).
- NVS shares that partition with other users (RF calibration, `hcbest` 2.9 KB + 0.5 KB, `hchist` 2.4 KB, LCD, splash keys ...).
  On the NVS model (the real ESP-IDF NVS code on the host) they leave **used 258 / free 498 of 756 entries**.
- Saving a blob rewrites it: the old and the new copy must exist at the same time, so the **largest document that can be saved is ≈ 5.75 KB**.
- A 6 + 6 pool configuration with schedules is ≈ **6.8 KB realistic** (every field at its maximum length: **10.9 KB**). It first
  fit while it was small, then stopped fitting: `nvs_set_blob` returned NOT_ENOUGH_SPACE.
- `flush_task` did not retry, so the edit lived only in RAM until the next reboot, then was gone.
- The web UI also did not look at `persisted:false` in the "restart" branch and re-read RAM, so it looked saved.

## 2. Fix: raw-flash settings store (no partition-table change)
- New A/B store in raw flash **0xFCC000 – 0xFDC000** (2 × 32 KB, after `hc_hist`, inside the 16 MB flash, outside every
  partition so OTA and the stock updater never touch it). Header (magic, seq, length, CRC32, token) is written last and read back;
  the older copy stays valid, so a power cut at any step leaves the old or the new document, never garbage. Capacity 32 KB: the
  max-length 6 + 6 document uses a third of it.
- NVS keeps a **slim copy** (all non-`hc_` keys: WiFi, stock pools, fan ... ≈ 1.7 KB, max 2.8 KB) plus a random token. Stock firmware
  behaviour (WiFi, a stock pool) therefore survives a downgrade.
- The token ties the raw store to this NVS: **"wipe settings" / a factory flash still resets everything** (NVS empty → the old raw
  copy is ignored).
- If the raw write fails the old NVS blob path is used as a fallback. Failed writes are retried (3×, every 4 s) by the flush task.
- Diagnostics: **System → Storage** shows NVS used / free / total entries, settings bytes of capacity, slot, save number, writes,
  failures, last error. `/api/v2/hc/mem` has the same under `config`.

### NVS usage before / after (model, other users present)
| | before (alpha.2) | after (alpha.3) |
|---|---|---|
| realistic 6+6 document | 6.8 KB blob → **fails on rewrite** | raw flash 6.8 KB of 32 KB (21 %) |
| max-length 6+6 document | 10.9 KB → **fails** | 10.9 KB of 32 KB (33 %) |
| NVS content for settings | up to 5.75 KB blob | 1.7 KB (2.8 KB at max stock field length) |
| NVS entries after save | used 258 + blob | used 348 of 756 (3000 rewrites OK) |

### Does my configuration survive the update?
Yes. First boot of alpha.3: no token and no raw store → the NVS `json_cfg` (alpha.2 document, 12 pool slots, schedules, miner
name ...) is loaded, the token is written to NVS **before** the first raw save, the document is saved to raw flash and verified,
then the slim copy replaces the big blob. A crash at any step leaves a readable NVS document and the migration is repeated.
All keys round-trip identically (tested). **Edits that were already lost (the unsaved DGB slots) cannot be recovered**: they were
never written. Re-enter them once.
Downgrade to alpha.2: you keep WiFi and the stock pools; the hcukOS keys (pools 3–6, backups, schedules, ...) are not in NVS any
more and come back when you update to alpha.3 again (the raw store is still there).

## 3. A failed save is never shown as success
- Every settings POST (pools, schedules, v2/miner, alerts, quiet hours, UI, splash mode) now waits for the flash write and
  returns `{ok:false, persisted:false, error}` on failure.
- The web UI treats that as an error: red "NOT saved: … Your changes are still in the form (not on the miner)" toast, **no
  restart, no reload**, the form keeps what you typed so you can press Save again.

## 4. Real block alert did not reach the push channel
Traced the real found-block path end to end: share → `checkForBestDiff` → `bestRecord` → `alertCheckNamed` → `alertService` →
LCD / web / webhook queue → `hookTask` → HTTPS POST. There is no code path that drops a real block on a particular connection,
but three things could make a real block silent while *Test alert* worked:
- the webhook has per-type ticks (**block** / best); the Test button **ignored** them, a real block did not;
- the single-shot HTTPS post had no retry (a TLS/DNS hiccup at the moment of the block = lost);
- skips were silent.
Now: a pure gate with a reason (webhook off / block tick off / no URL), a retry queue in PSRAM (back-off 5/15/60/180/600 s,
6 attempts for a block, 3 for others; 2xx = delivered, 408/429/5xx/transport = retry, other 4xx = give up), blocks are never displaced
by "new best", the message names coin, pool and worker, Simulate/Test show the gate text and the Alerts card shows "Last outbound
message …" with state and HTTP code. The stock Discord alerter is a separate path (`block_found_en`), unchanged.
Tested on all 12 connections (P1–P6 primary and backup).

## 5. Reset best shares
- **Reset best shares** now clears **only the Top Shares lists (Top 10 + Top 100) and the session best**. The period cards
  (24 h … 330 d, One Year, All Time), the daily history and Blocks Found stay.
- New separate danger button **⚠ Wipe period history** (two confirmations + OTP): clears period cards, daily history and Top Shares;
  All Time best and Blocks Found stay. "Reset all-time best" is unchanged.
- API: `POST best/reset` = top only, `POST best/reset-history` = wipe, `POST best/reset-alltime` = unchanged.

## 6. Hashrate chart (checked, not redesigned)
Code reviewed for the 30D view (hourly store, gap handling, axis, scale): nothing broken in the data path. One cosmetic bug fixed:
the 30D axis labels printed a bare hour ("9 Nov, 14"); they are now the date, the tooltip shows date and hh:mm.
Things to know: the 30D store is hourly averages (an hour is saved when it ends; the running hour is not drawn; a reboot loses the
partial hour), per-pool lines are the effective split × total hashrate, not a per-pool measurement.

## Flash layout
Factory-reset image now spans 0x0 – 0xFDC000 (also blanks the new settings store). Everything else as alpha.2.
