# Factory-reset flash (USB, esptool-js)

Use this when you want a **clean miner**: firmware, web UI, and a wipe of settings and custom images.

This is **not** the everyday update. For a normal update that keeps WiFi, pools, names and logos, use `FLASHING.md` (web OTA: `www.bin` then `esp-miner-NerdQX.bin`).

File: `hcukOS-v1.0.0-alpha.1-NERDQX-factory-reset.bin`

Flashing this image at `0x0`:

- installs the bootloader, partition table, firmware and web UI
- **erases NVS** (WiFi, pools, names, schedules, stats, Best Shares history)
- **erases custom images** in the `hc_media` region: splash slots, the LCD Home logo at `0xFB7000`, and the web header logo at `0xFBC000`

After it boots, the miner is in **AP setup**. You will have to re-enter WiFi and all pool settings.

## In the browser (esptool-js)

Use Chrome or Edge on a PC (Web Serial).

1. Connect the miner by USB-C and open https://espressif.github.io/esptool-js/
2. **Program**: set the baud rate to **921600** (use 115200 if that fails) → **Connect** → pick the ESP32-S3 port.
   If it does not connect: unplug, hold **BOOT**, plug in, release BOOT, then Connect again.
3. **Clear every existing row** in the file list (remove / delete each one). Leave no leftover files from a previous flash.
4. Add **exactly one row**:
   - Address: `0x0`
   - File: `hcukOS-v1.0.0-alpha.1-NERDQX-factory-reset.bin`
5. Do not add any other rows. You do not need a separate "Erase Flash" step: this image already blanks NVS and the logo areas.
6. Click **Program**. Wait until it finishes.
7. Power-cycle the miner (unplug USB / power, plug it back in).

## First boot after the reset

1. The miner starts its own WiFi access point (AP setup). Connect to that network and open the setup page.
2. Re-enter your WiFi details and all pool settings (host, worker, password, names, coin).
3. When it is on your network, open the web UI. **System** should show `hcukOS v1.0.0-alpha.1`.
4. The LCD Home logo is the HashChaserUK default. The web header banner is the default. Any previous splash images are gone.

## Command line (optional)

```
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 921600 write_flash 0x0 hcukOS-v1.0.0-alpha.1-NERDQX-factory-reset.bin
```

Use your serial port name in place of `/dev/ttyACM0` (Windows is often `COM3` or similar).

## Check the file first

```
sha256sum -c SHA256SUMS
```

Confirm the factory-reset line matches before you program.

## What this does not do

- It is not a web / OTA update. Do not upload this file in the Legacy Update card.
- It does not keep settings. If you only want new firmware and want to keep WiFi and pools, use `FLASHING.md` instead.
