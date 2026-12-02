# Flashing hcukOS v1.1.3-hc.beta1 on a NerdQX

| File | Use |
|---|---|
| `ota-upload/esp-miner-NerdQX.bin` | Firmware for the web UI update (the stock uploader requires this exact name) |
| `ota-upload/www.bin` | Web UI for the web UI update |
| `hcukOS-v1.1.3-hc.beta1-NERDQX-ota.bin` / `hcukOS-v1.1.3-hc.beta1-www.bin` | The same two files, with release names |
| `hcukOS-v1.1.3-hc.beta1-NERDQX-factory.bin` | Full 16 MB image for esptool at `0x0` (**wipes settings**) |
| `hcukOS-v1.1.3-hc.beta1-NERDQX.elf` | Only for decoding crash backtraces |

Check the files first: `sha256sum -c SHA256SUMS`

## A) Recommended: web UI update (keeps WiFi, pools and stats)
1. Open the miner's web UI → **Settings** → firmware update section.
2. Upload **`ota-upload/www.bin`** as the website file and wait for it to finish.
3. Upload **`ota-upload/esp-miner-NerdQX.bin`** as the firmware file. The miner reboots.
4. Hard-refresh the browser (Ctrl+F5). **System** should show `hcukOS v1.1.3-hc.beta1`, and the menu should have
   **Pools / Schedules / Best Shares**.
5. Everything behaves like stock until you enable the multi-pool manager: **Pools** → tick *Enable* → **Save
   pools** → **Restart now**.

## B) Full flash over USB with esptool (erases WiFi/pool settings)
The factory image covers the settings (NVS) area, so the miner starts in AP/setup mode afterwards, just like a
fresh device.
```bash
pip install esptool
# hold BOOT while plugging in / resetting to enter the bootloader if needed
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 --before default_reset --after hard_reset \
  write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 hcukOS-v1.1.3-hc.beta1-NERDQX-factory.bin
```
(On Windows use `-p COM5` etc. In a browser you can use https://espressif.github.io/esptool-js/ with address `0x0`.)

## Rolling back to stock NerdOS
Your settings stay. hcukOS never changes the stock pool mode, and the extra `hc_*` settings are ignored by stock.
- **Web UI (keeps settings):** upload the upstream files from the same Settings page:
  - firmware: https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/download/v1.1.3-rc.1/esp-miner-NerdQX.bin
  - web UI: https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/download/v1.1.3-rc.1/www.bin
- **USB full flash (wipes settings):**
  - factory image: https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/download/v1.1.3-rc.1/esp-miner-factory-NerdQX-v1.1.3-rc.1.bin
  - or the official web flasher (it picks official releases): https://shufps.github.io/nerdqaxe-web-flasher/
- Release page: https://github.com/shufps/ESP-Miner-NerdQAxePlus/releases/tag/v1.1.3-rc.1
- There's no public `v1.1.3-exit.1` release on GitHub. If your miner showed that exact version, it probably came
  from the web flasher or a private build. In that case pick it again in the web flasher, or use rc.1 above, which
  is the newest v1.1.3 code in the repo.
- If you used the multi-pool mode with pools in slots 3–6, stock only knows slots 1–2 (primary/fallback).

Safety: beta firmware. Stay near the miner for the first run of any schedule that raises frequency/voltage, and watch
ASIC and VR temperatures.
