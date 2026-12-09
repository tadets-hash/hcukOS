# Flashing hcukOS v2.0.0-alpha.4 (NerdQX / NerdQAxe++)

| File | Use |
|---|---|
| `www.bin` | Web UI. Web update (upload this first), or USB at `0x410000` |
| `esp-miner-NerdQX.bin` / `esp-miner-NerdQAxe++.bin` | Firmware (app). Web update (the stock uploader needs this exact name), or USB at `0x10000` |
| `esp-miner-factory-<Model>-v2.0.0-alpha.4.bin` | Full image (0x0 – 0xF12000). USB at `0x0` **wipes settings**, keeps splash images, logos and best-share history. Also the file the web updater reads (only its app + web parts) |
| `hcukOS-v2.0.0-alpha.4-<BOARD>-factory-reset.bin` | Clean install (0x0 – 0xFDC000): also blanks splash images, both logos, the long best-share history and the settings store |
| `otadata-blank.bin` | 8 KB of 0xFF, for USB at `0xF10000` (keep-settings USB method only) |
| `SHA256SUMS` | `sha256sum -c SHA256SUMS` |

Only flash the files for **your** model. NerdQAxe++ files are untested on hardware in this alpha.

## A) Web update (keeps all settings) — recommended
1. Settings → **Legacy Update** (Danger Zone / Advanced if hidden) → *Manual WWW update* → `www.bin` → Flash.
2. Same card → *Manual firmware update* → `esp-miner-<Model>.bin` → Flash. The miner restarts (power-cycle if it hasn't after 30 s).
3. **System** shows `hcukOS v2.0.0-alpha.4`. From alpha.3 nothing is migrated: the settings store, partition table and every
   setting format are unchanged. (Coming straight from alpha.2, the alpha.3 migration still runs on the first boot.) System → Storage shows the settings store.
4. On the next boot the LCD keeps your splash with a status line, then goes straight to the hcukOS Stats screen.

Kept: WiFi, pools, multi-pool, schedules, stats, best shares, splash images and logos.

## B) USB (esptool-js, Chrome/Edge)
https://espressif.github.io/esptool-js/ → baud 921600 → Connect (hold BOOT while plugging in if needed).
- Keep settings: `0x10000` → `esp-miner-<Model>.bin`, `0xF10000` → `otadata-blank.bin`, `0x410000` → `www.bin`.
- Wipe settings: one row `0x0` → `esp-miner-factory-<Model>-v2.0.0-alpha.4.bin`.
- Clean install: clear every row, one row `0x0` → `hcukOS-v2.0.0-alpha.4-<BOARD>-factory-reset.bin`. Do not "Erase Flash".
Power-cycle afterwards. After a wipe the miner starts in AP mode for WiFi setup.

## Going back
- To v2.0.0-alpha.3: its `www.bin` then `esp-miner-NerdQX.bin` (web update). Same storage, nothing is lost; the stock screen shows again
  after the splash and the 30D chart button returns.
- To v2.0.0-alpha.1 or v1.0.0-alpha.1: its `www.bin` then `esp-miner-NerdQX.bin`. v1 ignores the `hc_hist` area (harmless); alpha.2 keeps WiFi and stock pools but not the hcukOS settings (they return with alpha.3) and the new settings keys.
- To official NerdOS: Settings → Release & Update → "Show official NerdQAxe releases" (overwrites hcukOS), or the upstream files.

## Recovery
3 bad boots → SAFE MODE (stock screens, multi-pool and schedules off) · hold button 1 for 3 s at power-up → multi-pool settings
cleared · `http://<miner-ip>/recovery` · Splash Images → Running LCD → untick "hcukOS LCD screens".
