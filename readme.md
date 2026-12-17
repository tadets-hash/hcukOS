<p align="center"><img src="docs/images/hcukos-banner.png" alt="hcukOS by HashChaserUK" width="100%"></p>

# hcukOS

**Custom firmware for the NerdQX and NerdQAxe++ Bitcoin miners, built by [HashChaserUK](https://x.com/HashChaserUK) for home solo mining.**
*Sortem Venor - I hunt fortune.*

[![Latest release](https://img.shields.io/github/v/release/tadets-hash/hcukOS?include_prereleases&label=release)](https://github.com/tadets-hash/hcukOS/releases)
[![License: GPL v3](https://img.shields.io/badge/license-GPLv3-blue.svg)](LICENSE)

hcukOS is a modified fork of [shufps/ESP-Miner-NerdQAxePlus](https://github.com/shufps/ESP-Miner-NerdQAxePlus) (NerdOS) **v1.1.3-rc.1**, licensed under the GNU GPL v3. It is **not** supported by the upstream authors, so please don't report hcukOS issues upstream.

> [!WARNING]
> Only flash the files for **your** board. hcukOS is not built or tested for any board outside the table below.

## Supported boards

| Device | `BOARD` | ASIC | hcukOS v2 |
| --- | --- | --- | --- |
| NerdQX | `NERDQX` | 4x BM1370 | ✅ supported, tested |
| NerdQAxe++ Rev 6.1 | `NERDQAXEPLUS2` | 4x BM1370 | ✅ supported, tested |
| NerdQAxe++ Rev 5.1 | `NERDQAXEPLUS2` | 4x BM1370 | ✅ supported, tested |
| NerdQAxe++ Rev 5.1 Hydro | `NERDQAXEPLUS2` | 4x BM1370 | ✅ supported, tested |
| Every other NerdOS board (NerdAxe, Gamma, Gaia, NerdQAxe+, NerdHaxe, NerdOCTAXE, NerdEKO, Q1370, Q1373) | - | - | ❌ not supported |

All NerdQAxe++ revisions use the same `NERDQAXEPLUS2` image; the Rev 7 regulator is detected at run time.

## Features

- **Multi-pool:** up to 6 pools (4 on the NerdQAxe++) with a hashrate split, each with its own backup pool, worker and start difficulty.
- **Schedules and Quiet Hours:** switch pools, split, frequency and voltage by time of day; Quiet Hours dims the LCD, with an option to wake it for a new all-time best share.
- **New web dashboard:** 24-hour radial clock graph, per-pool heartbeat, classic chart, per-pool block template and fans.
- **Best Shares:** long history, daily bests, odds, blocks found, CSV export, and a reset that keeps the all-time best.
- **Alerts:** LCD, web, Discord and Telegram.
- **hcukOS LCD screens:** Stats screen with bold IP, user splash images, uploadable LCD home logo and web header logo, safe mode and watchdogs.
- **Swarm:** finds the other miners on your network and lists them as they answer.
- **Settings backup and restore,** plus GitHub updates from the web UI that keep your settings.
- Works with HashWatcher and other apps that read the standard `/api/system/info` endpoint.

Full change list: [docs/hcukos/CHANGES.md](docs/hcukos/CHANGES.md).

## Install and update

Download the files for your board from the [latest release](https://github.com/tadets-hash/hcukOS/releases) and follow [docs/hcukos/FLASHING.md](docs/hcukos/FLASHING.md).

- **Already on hcukOS v2:** Settings → Release & Update → select the new version → keep **Keep Settings** ticked → Install from GitHub.
- **Clean install (USB):** in Chrome or Edge open [esptool-js](https://espressif.github.io/esptool-js/), one row at `0x0` → `hcukOS-<version>-<BOARD>-factory-reset.bin`.
- **Check the files first:** `sha256sum -c SHA256SUMS`.
- **Recovery:** 3 bad boots start SAFE MODE; holding button 1 for 3 s at power-up clears multi-pool settings; `http://<miner-ip>/recovery` is always there.

> [!NOTE]
> 💛 **Fresh-install pools.** Until you add your own pools, a freshly installed or factory-reset miner donates its hashrate: 50% to the [256 Foundation](https://www.256foundation.org/) and 50% to [Justice for Fury](https://x.com/justiceforfury) (`pool.256foundation.org:3333` and `stratum.directpool.io:3333` to `bc1qjrgp…w6p84`, backups `solo.ckpool.org:3333` and `public-pool.io:13333`). A banner says so until you change them. Updating with settings kept never changes your saved pools.

## Building

See [docs/hcukos/README.md](docs/hcukos/README.md). Short version: build the web UI (`cd main/http_server/axe-os && npm ci && npm run build`), then `export BOARD=NERDQX` (or `NERDQAXEPLUS2`), `idf.py set-target esp32s3`, `idf.py build`. Unit tests: `sh test/hcukos/run_tests.sh`.

## License and source

hcukOS is free software under the [GNU General Public License v3](LICENSE). It is a **modified version** of
[shufps/ESP-Miner-NerdQAxePlus](https://github.com/shufps/ESP-Miner-NerdQAxePlus) (NerdOS) v1.1.3-rc.1, changed by
HashChaserUK from 2 December 2026 onwards (hcukOS v2.0.0 released 17 December 2026). The changes are listed in
[docs/hcukos/CHANGES.md](docs/hcukos/CHANGES.md) and the git history. The complete corresponding source for every
published binary is the git tag of the same name in this repository (e.g. [v2.0.0](https://github.com/tadets-hash/hcukOS/tree/v2.0.0)),
also attached to each release as `hcukOS-<version>-source.tar.gz`. All upstream copyright and license notices are kept.

## Credits

**shufps** and the NerdOS / ESP-Miner-NerdQAxePlus contributors, the BitAxe devs (@skot, @ben, @jhonny), NerdAxe dev @BitMaker, **phil31**, **IxTech**, and **plebbase**. All upstream copyright notices are kept.

Upstream NerdOS is now feature-frozen and continues in Rust as [shufps/nerd-os-rs](https://github.com/shufps/nerd-os-rs).

---

<details>
<summary>Upstream NerdOS README (build details, core dumps, Grafana, API)</summary>

## Building the firmware

The firmware is built **with Docker only**. The image contains ESP-IDF 5.3.6, Node 20 for the web UI and the flashing tools, so nothing else needs to be installed on the system.

### Quick start

```bash
# clone with submodules (or run `git submodule update --init --recursive` later)
git clone --recursive https://github.com/shufps/ESP-Miner-NerdQAxePlus
cd ESP-Miner-NerdQAxePlus

# build the Docker image (only once)
cd docker && ./build_docker.sh && cd ..

# select the board (see the table above) and build
export BOARD="NERDQAXEPLUS2"
./docker/idf.sh set-target esp32s3
./docker/idf.sh build
```

Afterwards you will find `esp-miner.bin` and `www.bin` in the `build` directory. After changing the source code, `./docker/idf.sh build` is enough. After switching the board, run `set-target` again.

### Working inside the Docker shell

For everything beyond a plain build, start a shell in the container:

```bash
./docker/idf-shell.sh
```

The repository is mounted to `/home/builder/project`, and `/dev` is passed through for flashing. The shell provides `idf.py`, `esptool.py`, `bitaxetool` and `nvs_partition_gen.py`. The `builder` user has `uid:gid = 1000:1000` (like the main user on *buntu/Mint). Leave the shell with `exit`.

Build and flash with your config (inside the shell):

```bash
export BOARD="NERDQAXEPLUS2"
idf.py set-target esp32s3
idf.py menuconfig   # optional, to change the sdkconfig
idf.py build

# either: merge all partitions into a factory binary and flash it with bitaxetool
./merge_bin.sh nerdqaxe+.bin
bitaxetool --config config.cvs --firmware esp-miner-factory-nerdqaxe+.bin -p /dev/ttyACM0

# or: create the config partition yourself, merge everything and flash with esptool
nvs_partition_gen.py generate config.cvs config.bin 12288
./merge_bin_with_config.sh nerdqaxe+.bin
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 460800 \
  --before=default_reset --after=hard_reset write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 nerdqaxe+.bin
```

### Persistent panic core dumps

Panic core dumps are an **opt-in diagnostic feature and are disabled in normal builds**. The raw dump can contain WiFi/pool credentials and other task RAM, and its HTTP download endpoint would expose that on the LAN, so it is only compiled in when explicitly requested. The single switch is `CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH`: `sdkconfig.coredump` enables it, and the firmware compiles the download endpoint in exactly when it is set.

In CI, tick the **`enable_coredump`** checkbox when dispatching the build workflow. If the tag belongs to a **pre-release**, the diagnostic build is published like any other pre-release (GitHub release and webflasher) and additionally attaches the matching `esp-miner-<board>.elf`. If the tag belongs to a stable release, the workflow fails, so a stable release never ships the download endpoint. Without a release, the build is only uploaded as workflow artifacts with a `-coredump` suffix (ELF included). For a local diagnostic build, layer the opt-in config on top of the defaults inside the Docker shell (`set-target` regenerates `sdkconfig`):

```bash
export SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.coredump"
idf.py set-target esp32s3
idf.py build
```

Run `unset SDKCONFIG_DEFAULTS` and `idf.py set-target esp32s3` again to return to a normal build.

When enabled, firmware panic core dumps are stored in the existing 64K `coredump` flash partition. The dump uses ESP-IDF's ELF format and includes task registers and stacks, but not a full DRAM/heap capture. Keep the ELF from the exact firmware build that produced the dump.

On coredump-enabled builds the System status page shows a download button (hidden otherwise, driven by the `coreDumpDownload` capability from `/api/v2/identify`) for the last valid dump without erasing it. The download is deliberately user-initiated and uses the normal OTP/session protection when OTP is enabled. The filename includes the board, firmware version, and the crashing application's ELF SHA-256 from the dump itself to identify the matching build, even if firmware has since been updated. Decode the downloaded raw file with the exact matching board ELF (inside the Docker shell):

```bash
esp-coredump --chip esp32s3 info_corefile --core coredump_<board>_<version>_<elf-sha256>_<timestamp>.bin --core-format raw esp-miner-<board>.elf
```

From the matching local build directory, ESP-IDF can retrieve and decode the dump directly:

```bash
idf.py -p <PORT> coredump-info
```

To retain the raw partition before decoding it with a downloaded release ELF:

```bash
parttool.py --port <PORT> read_partition --partition-name coredump --output coredump.bin
esp-coredump --chip esp32s3 info_corefile --core coredump.bin --core-format raw esp-miner-<board>.elf
```

Use a development device to validate the path. There is no production crash endpoint. For a temporary local test, add `ESP_ERROR_CHECK(ESP_FAIL);` in `app_main()` after normal startup tasks have been created, save that build's ELF, build and flash it, then remove the line. A successful decode identifies the crashed task, program counter, and backtrace.

Five task snapshots is the intended conservative limit for this partition. The ESP-IDF 5.3 revision currently used by CI defines this setting but does not enforce it in the core-dump writer, so a dump taken with many heavily used task stacks can still exceed 64K. Full-load validation is required when the toolchain changes.

Core dumps can contain credentials and other sensitive values present in task RAM. They are not uploaded automatically; do not casually share or attach a raw dump without reviewing how it will be handled.

## Grafana monitoring

<img src="https://github.com/user-attachments/assets/3c485428-5e48-4761-9717-bd88579a747d" width="600px">

The firmware supports InfluxDB, and the repository provides an installation with a Grafana dashboard that can be started with a few bash commands: [monitoring/](monitoring/)

## API

The REST API of the web UI is documented in [docs/API.md](docs/API.md).


</details>
