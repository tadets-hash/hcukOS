# Flashing hcukOS v1.1.3-hc.beta2 on a NerdQX

| File | Use |
|---|---|
| `ota-upload/esp-miner-NerdQX.bin` | Firmware for the web UI update (the stock uploader requires this exact name) |
| `ota-upload/www.bin` | Web UI for the web UI update |
| `hcukOS-v1.1.3-hc.beta2-NERDQX-ota.bin` / `hcukOS-v1.1.3-hc.beta2-www.bin` | The same two files, with release names |
| `hcukOS-v1.1.3-hc.beta2-NERDQX-factory.bin` | Full image for esptool at `0x0` (**wipes settings**) |
| `otadata-blank.bin` | 8 KB of 0xFF for the USB "app only" recovery (section C) |
| `hcukOS-v1.1.3-hc.beta2-NERDQX.elf` | Only for decoding crash backtraces |

Check the files first: `sha256sum -c SHA256SUMS`

## A) Recommended: web UI update (keeps WiFi, pools and stats)
Works from stock NerdOS, from hcukOS beta1, and from a miner restored with a stock USB flash.
1. Open the miner's web UI → **Settings** → firmware update section.
2. Upload **`ota-upload/www.bin`** as the website file and wait for it to finish.
3. Upload **`ota-upload/esp-miner-NerdQX.bin`** as the firmware file. The miner reboots.
4. Hard-refresh the browser (Ctrl+F5). You should see:
   - the navy/gold/orange **hcukOS** theme with the HashChaserUK banner;
   - **System** showing `hcukOS v1.1.3-hc.beta2`;
   - **Pools / Schedules / Best Shares / Splash** in the menu.
5. The LCD shows the HashChaserUK splash, then the new **Home** screen. Button 1 cycles through
   Home → Pools → Temps → Best → the stock screens.
6. Everything mines stock-like until you enable the multi-pool manager on the **Pools** page.

> If you were on beta1 with multi-pool enabled and it is still hung, update over the web UI first while the hang is
> not active. See section C if you cannot reach the web UI.

## B) Full flash over USB with esptool (erases WiFi/pool settings)
```bash
pip install esptool
# hold BOOT while plugging in / resetting to enter the bootloader if needed
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 --before default_reset --after hard_reset \
  write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 hcukOS-v1.1.3-hc.beta2-NERDQX-factory.bin
```
(On Windows use `-p COM5` etc. In a browser you can use https://espressif.github.io/esptool-js/ with address `0x0`.)

## C) Recovery
**Built into beta2.** Any of these turns the multi-pool manager off and clears the hcukOS profile and schedules.
Pools 1–6, WiFi and stats are kept.
- **Automatic:** 2 boots in a row ending within 60 s (the 3rd boot is safe), or the pool-manager lock stuck for 2 min, puts the miner into
  **SAFE MODE** (stock-like mining). It shows on the LCD header and as a red banner on the Pools page.
- **Button:** hold **button 1** (GPIO14, *not* BOOT) for 3 s while powering on.
  - Holding **BOOT** (GPIO0) at power-up enters the ESP32 download mode instead, which is harmless: just power-cycle.
- **Web:** `http://<miner-ip>/recovery` → "Reset hcukOS multi-pool + schedules", or Pools page →
  "Reset multi-pool settings (recovery)".

**A hung beta1 without USB:**
1. Block the miner's internet access but keep your LAN. For example, unplug the router's WAN cable, or block the
   miner's IP in the router.
2. Power-cycle the miner. With no pool reachable, beta1 cannot deadlock, so the web UI and LCD come up.
3. Install beta2 via section A, or untick *Enable* on the Pools page, then save and restart.
4. Reconnect the internet.

**USB "app only" (keeps settings):** write the firmware to the factory app slot and blank `otadata`, so the
bootloader starts the factory slot instead of the hung OTA slot:
```bash
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 write_flash \
  0x10000 ota-upload/esp-miner-NerdQX.bin  0xf10000 otadata-blank.bin
# optional: also refresh the web UI partition
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 write_flash 0x410000 ota-upload/www.bin
```
NVS (settings, at `0x9000`) and the splash images are not touched. Writing only `0x10000` without blanking
`otadata` does **not** work after an OTA update: the bootloader keeps starting `ota_0`/`ota_1`.

Partition layout (unchanged from stock):

| Region | Offset |
|---|---|
| nvs | 0x9000 |
| phy | 0xF000 |
| factory | 0x10000 |
| www | 0x410000 |
| ota_0 | 0x710000 |
| ota_1 | 0xB10000 |
| otadata | 0xF10000 |
| coredump | 0xF12000 |
| splash images (outside the table) | 0xF30000 |

## Rolling back to stock NerdOS
Your settings stay. hcukOS never changes the stock pool mode, and stock ignores the extra `hc_*` settings.
- **Web UI (keeps settings):** upload the upstream files from the same Settings page:
  - firmware: https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/download/v1.1.3-rc.1/esp-miner-NerdQX.bin
  - web UI: https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/download/v1.1.3-rc.1/www.bin
- **USB full flash (wipes settings):**
  - https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/download/v1.1.3-rc.1/esp-miner-factory-NerdQX-v1.1.3-rc.1.bin
  - or https://shufps.github.io/nerdqaxe-web-flasher/
- Stock ignores the uploaded splash images. They stay in unused flash until a full erase.

Safety: beta firmware. Stay near the miner for the first run of any schedule that raises frequency/voltage, and watch
ASIC and VR temperatures.
