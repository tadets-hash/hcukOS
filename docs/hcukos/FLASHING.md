# Flashing hcukOS v1.0.0-alpha.1 on a NerdQX

| File | Use |
|---|---|
| `www.bin` | Web UI. Web update (upload this first), or USB at `0x410000` |
| `esp-miner-NerdQX.bin` | Firmware (app). Web update (the stock uploader needs this exact name), or USB at `0x10000` |
| `hcukOS-v1.0.0-alpha.1-NERDQX-factory-reset.bin` | Full factory-reset image for USB at `0x0` only. **Wipes settings, splash images, and both custom logos.** Step-by-step: `FLASHING-FACTORY.md` |
| `otadata-blank.bin` | 8 KB of 0xFF, for USB at `0xF10000` (only with the keep-settings USB method) |
| `FLASHING-FACTORY.md` | How to flash the factory-reset image in esptool-js (one row at `0x0`) |
| `SHA256SUMS` | Check the files first: `sha256sum -c SHA256SUMS` |

The partition table matches stock through the coredump: nvs 0x9000, factory 0x10000 (4M), www 0x410000 (3M), ota_0 0x710000,
ota_1 0xB10000, otadata 0xF10000, coredump 0xF12000. Splash images (0xF30000) and the logo areas (home 0xFB7000, header 0xFBC000, ending 0xFC4000) are now declared as the `hc_media` data partition. App and www OTA never touch that region.

## A) Recommended for this beta: web update (keeps all settings)
This also tests the OTA path. If it goes wrong, USB (B) always recovers it.
1. Open the miner's web UI → **Settings**. If the **Legacy Update** card isn't visible, switch on the Danger Zone
   (the advanced toggle on the settings/edit page: Advanced or Pro).
2. **Legacy Update** card → *Manual WWW update* → **Browse** → `www.bin` → **Flash**. Wait for 100 % / complete.
   The page may reload into the new web UI. That's fine: the beta5 firmware serves it; only the new beta6 features stay empty until step 3.
3. Same card → *Manual firmware update* → **Browse** → `esp-miner-NerdQX.bin` → **Flash**. The miner writes the next OTA slot,
   switches to it and restarts.
4. **If it reports success but doesn't restart within about 30 s, power-cycle it.** The new firmware is already selected.
5. Open the web UI again (allow about 30–60 s). **System** should show `hcukOS v1.0.0-alpha.1`.

What's kept: WiFi, pools, multi-pool settings, schedules, stats, Best Shares history, uploaded splash images, and custom logos.
OTA only writes the www partition and the inactive app slot. NVS (0x9000) and the `hc_media` region (splash + logos) are never touched.
The OTA endpoints `/api/system/OTA` and `/api/system/OTAWWW` are unchanged from stock and beta4. Between step 2 and step 3 the new web UI runs on beta5 firmware: the Coin dropdowns, logo cards and reset-all-time button will not work until step 3. That is expected.

## B) USB factory-reset: one row at 0x0 (wipes WiFi, pools, splash images and logos)
This is the clean-install path. Follow the full steps in **`FLASHING-FACTORY.md`**: in esptool-js, clear every other row, add a single row at `0x0` pointing at `hcukOS-v1.0.0-alpha.1-NERDQX-factory-reset.bin`, Program, then power-cycle. The miner starts in AP mode. Re-enter WiFi and all pool settings.

This image also blanks NVS (`0x9000`) and the logo/splash region through `0xFC4000`. You do not need a separate Erase Flash step.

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
- Back to beta5: its zip (`hcukOS-beta5-flash.zip`), the same way. Beta5 ignores the per-pool coin setting and the logo areas (0xFB7000–0xFC4000, harmless).

Beta firmware: stay near the miner for the first run of any schedule that raises frequency or voltage.

## New in beta6 that matters for flashing
- Per-pool coin is **Auto** after the update. Check each pool's tab in Dashboard → Block template: a pool showing `?` needs the coin set by hand on the Pools page.
- Uploaded logos (LCD home logo, web header logo) are stored in the `hc_media` region after the splash images. They survive OTA. To wipe them along with settings, use the factory-reset image (`FLASHING-FACTORY.md`). The Reset buttons on the web UI also remove an individual logo without a full flash.
- Take a Settings backup after flashing (System → Settings backup). The per-pool coin is included; the logos are not.

## New in beta6.1 that matters for flashing
- This is a small fix on top of beta6 (pool Name and Coin now survive a restart; Best Shares chart labels; LCD Home logo actually appears in the box). Flash the same way for an update that keeps settings: `www.bin` then `esp-miner-NerdQX.bin`.
- On the first boot, leftover pre-migration NVS keys in the `main` namespace are deleted (the live settings stay in the `json_cfg` blob). That only frees space; your pools and WiFi are not cleared.
- A full wipe (settings + logos + splash images) uses the factory-reset image. See `FLASHING-FACTORY.md`.
