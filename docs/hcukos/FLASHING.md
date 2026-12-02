# Flashing hcukOS v1.1.3-hc.beta4 on a NerdQX

| File | Use |
|---|---|
| `www.bin` | Web UI. Web update (upload this first), or USB at `0x410000` |
| `esp-miner-NerdQX.bin` | Firmware (app). Web update (the stock uploader needs this exact name), or USB at `0x10000` |
| `hcukOS-v1.1.3-hc.beta4-NERDQX-factory.bin` | Full image for USB at `0x0` only (bootloader + partition table + app + web + blank otadata). **Wipes settings** |
| `otadata-blank.bin` | 8 KB of 0xFF, for USB at `0xF10000` (only with the keep-settings USB method) |
| `SHA256SUMS` | Check the files first: `sha256sum -c SHA256SUMS` |

The partition table is the same as stock and beta3: nvs 0x9000, factory 0x10000 (4M), www 0x410000 (3M), ota_0 0x710000,
ota_1 0xB10000, otadata 0xF10000, coredump 0xF12000, plus splash images at 0xF30000 (outside the table).

## A) Recommended for this beta: web update (keeps all settings)
This also tests the OTA path. If it goes wrong, USB (B) always recovers it.
1. Open the miner's web UI → **Settings**. If the **Legacy Update** card isn't visible, switch on the Danger Zone
   (the advanced toggle on the settings/edit page: Advanced or Pro).
2. **Legacy Update** card → *Manual WWW update* → **Browse** → `www.bin` → **Flash**. Wait for 100 % / complete.
   The page may reload into the new web UI. That's fine: the old firmware works with it, because the API is unchanged.
3. Same card → *Manual firmware update* → **Browse** → `esp-miner-NerdQX.bin` → **Flash**. The miner writes the next OTA slot,
   switches to it and restarts.
4. **If it reports success but doesn't restart within about 30 s, power-cycle it.** The new firmware is already selected.
5. Open the web UI again (allow about 30–60 s). **System** should show `hcukOS v1.1.3-hc.beta4`.

What's kept: WiFi, pools, multi-pool settings, schedules, stats, Best Shares history and uploaded splash images.
OTA only writes the www partition and the inactive app slot. NVS (0x9000) and the splash area are never touched.
The OTA endpoints `/api/system/OTA` and `/api/system/OTAWWW` are unchanged from stock and beta3.

## B) USB fallback: one row, full factory image (wipes WiFi / pools / stats)
Use Chrome or Edge on a PC (Web Serial).
1. Connect the miner by USB-C and open https://espressif.github.io/esptool-js/
2. **Program**: baud **921600** (115200 if it fails) → **Connect** → pick the ESP32-S3 port.
   If it doesn't connect: unplug, hold **BOOT**, plug in, release, then Connect again.
3. Add **one** row only: `0x0` → `hcukOS-v1.1.3-hc.beta4-NERDQX-factory.bin` → **Program**. Do not press "Erase Flash".
4. Power-cycle. The miner starts in AP mode for WiFi setup (settings were wiped).

Command line: `esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 921600 write_flash 0x0 hcukOS-v1.1.3-hc.beta4-NERDQX-factory.bin`

USB that keeps settings (three rows instead of one): `0x10000` → `esp-miner-NerdQX.bin`, `0xF10000` → `otadata-blank.bin`,
`0x410000` → `www.bin`.

## What you should see
- LCD: boot splash, then the stock mining screen for the first 15–60 s. Once WiFi, web and mining are up, it switches to the
  **hcukOS home screen**: total hashrate, logo tile, a split bar with every pool, and chips.
  Button 1 cycles Home → Pools → Temps → Best → (your images) → the stock screens.
- If the hcukOS screens can't be built, the LCD stays on the beta3 stock-recoloured screens. Mining and the web keep running.
  Splash Images → Running LCD shows why.
- Web: no NerdQX logo at the top left. With multi-pool on, the dashboard shows every pool. Bottom right reads "hcukOS · forked
  from NerdOS / Powered by IxTech".

## Recovery
- 3 bad boots in a row → SAFE MODE: stock screens, multi-pool and schedules off.
- Hold **button 1** (not BOOT) for 3 s at power-up → multi-pool settings cleared.
- `http://<miner-ip>/recovery`.
- Turn off the hcukOS LCD screens: Splash Images → Running LCD → untick "hcukOS LCD screens" → restart.
- Back to stock: upstream v1.1.3-rc.1 `www.bin` then `esp-miner-NerdQX.bin` via the same Legacy card, or the upstream factory
  image at 0x0: https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/tag/v1.1.3-rc.1
- Back to beta3: its zip (`hcukOS-beta3-flash.zip`), the same way.

Beta firmware: stay near the miner for the first run of any schedule that raises frequency or voltage.
