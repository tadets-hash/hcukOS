# Flashing hcukOS v1.1.3-hc.beta3 on a NerdQX

| File | Use |
|---|---|
| `ota-upload/esp-miner-NerdQX.bin` | Firmware (app). USB at `0x10000`, or the web UI update (the stock uploader requires this exact name) |
| `ota-upload/www.bin` | Web UI. USB at `0x410000`, or the web UI update |
| `otadata-blank.bin` | 8 KB of 0xFF. USB at `0xF10000` (makes the bootloader start the factory slot at `0x10000`) |
| `hcukOS-v1.1.3-hc.beta3-NERDQX-factory.bin` | Full image for USB at `0x0` (**wipes settings**) |
| `hcukOS-v1.1.3-hc.beta3-NERDQX-ota.bin` / `hcukOS-v1.1.3-hc.beta3-www.bin` | Same as the two ota-upload files, with release names |
| `hcukOS-v1.1.3-hc.beta3-NERDQX.elf` | Only for decoding crash backtraces |

Check the files first: `sha256sum -c SHA256SUMS`

Partition table (checked against the beta3 build, unchanged from stock):

| Region | Offset | Size |
|---|---|---|
| nvs (settings) | 0x9000 | 24K |
| phy_init | 0xF000 | 4K |
| factory (app) | **0x10000** | 4M |
| www (web UI) | **0x410000** | 3M |
| ota_0 | 0x710000 | 4M |
| ota_1 | 0xB10000 | 4M |
| otadata | **0xF10000** | 8K |
| coredump | 0xF12000 | 64K |
| splash images (outside the table) | 0xF30000 | – |

## A) Recommended: USB with the browser flasher, keeping settings
Use Chrome or Edge on a PC; Web Serial is needed.
1. Connect the miner by USB-C. Open https://espressif.github.io/esptool-js/
2. In **Program**: baud rate **921600** (use 115200 if it fails), click **Connect** and pick the ESP32-S3 port
   (often "USB JTAG/serial debug unit").
   - If it does not connect: unplug, hold **BOOT**, plug in, release BOOT, then Connect again.
3. Add three rows with **Add File** (flash address → file):
   - `0x10000` → `esp-miner-NerdQX.bin`
   - `0xF10000` → `otadata-blank.bin`
   - `0x410000` → `www.bin`
4. Click **Program**. Do **not** press "Erase Flash". Wait for all three to finish.
5. Unplug and replug the power (or press reset). The miner starts hcukOS beta3 from the factory slot.
   - Settings (NVS at `0x9000`, which you are not writing) and uploaded splash images are kept.
   - Blanking `otadata` is required: after any web OTA update the bootloader would otherwise keep starting
     `ota_0`/`ota_1` and ignore `0x10000`.

The same with the esptool command line:
```bash
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 921600 write_flash \
  0x10000 esp-miner-NerdQX.bin  0xf10000 otadata-blank.bin  0x410000 www.bin
```

## B) Fallback: full factory image (wipes WiFi / pools / stats)
In esptool-js: one row `0x0` → `hcukOS-v1.1.3-hc.beta3-NERDQX-factory.bin` → Program. The miner then starts in AP mode
for the WiFi setup. With the command line:
```bash
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 921600 write_flash 0x0 hcukOS-v1.1.3-hc.beta3-NERDQX-factory.bin
```
Back to stock: the same with the upstream factory image
https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/download/v1.1.3-rc.1/esp-miner-factory-NerdQX-v1.1.3-rc.1.bin
(or https://shufps.github.io/nerdqaxe-web-flasher/).

## C) Web UI update (possible, but USB is preferred for this beta)
Upload `www.bin`, then `esp-miner-NerdQX.bin` on the Settings page. **If the page reports success but the miner
does not restart (seen with stock rc.1), wait about 30 s and power-cycle it.** The new firmware is already selected at
that point.

## What you should see
- LCD: the HashChaserUK splash (or your uploaded one), then the **stock NerdOS screens in the hcukOS colours**.
  The settings screen shows the pool number, share (`60%`, `60% BKP`, `OFFLINE`, `REDIST`) and the active schedule.
- Web UI: the hcukOS theme. **System** shows `hcukOS v1.1.3-hc.beta3`.
- If the LCD stays dark, the web UI and mining should **still** come up. That is the beta3 fix; please report it.

## Recovery
- **Automatic:** 3 bad boots in a row (crash, watchdog, or start-up hang: no web server within 90 s) → **SAFE MODE**:
  stock LCD images and splash, multi-pool + schedules off. The Pools page shows a red banner.
- **Button:** hold **button 1** (GPIO14, *not* BOOT) for 3 s while powering on → multi-pool settings cleared.
- **Web:** `http://<miner-ip>/recovery`, or Pools page → "Reset multi-pool settings (recovery)".
- Saving the Pools/Schedules page leaves safe mode.

## Rolling back to stock NerdOS (keeps settings)
USB as in A) with the upstream `esp-miner-NerdQX.bin` and `www.bin` from
https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/tag/v1.1.3-rc.1 (plus `otadata-blank.bin`). Stock ignores the
`hc_*` settings.

Safety: beta firmware. Stay near the miner for the first run of any schedule that raises frequency/voltage, and watch
ASIC and VR temperatures.
