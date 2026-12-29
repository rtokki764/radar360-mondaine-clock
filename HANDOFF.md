# Engineering Handoff — GeekMagic Radar 360 Custom Clock Firmware

This document gives any engineer or AI complete, verified ground truth to immediately understand, modify, build, archive, and deploy firmware for this **GeekMagic Radar 360 (RD03)** device.

- **Repository**: `https://github.com/rtokki764/radar360-mondaine-clock` (public, branch `main`)
- **Local Workspace**: `c:\Testbed\ai_usage_gauge`
- **Current Deployed Version**: `zodiac-bezit` **`v1.3.3`** (commit `18d5dbc`)
- **Current Office LAN IP**: `http://192.168.0.53` (fallback SoftAP: `AI-Gauge-Setup` / `http://192.168.4.1`)

---

## 1. Hardware Identity & Verified Pinout

- **Product**: GeekMagic **Radar 360** (Model `RD03`, stock firmware ID `radar21en`, stock version `0.4.42`)
- **PCB Silkscreen**: `R V2.0 / 20260926`
- **MCU Module**: `ESP32-S3-N16R8` (QFN56 rev v0.2, Dual-core 240 MHz, **16 MB Flash**, **8 MB Octal PSRAM**, MAC `1c:e4:cb:b4:ce:54`)
- **Display**: 2.1" round IPS, **360×360 RGB565** (native ~242 PPI), 12-pin FPC `FPC:HD210022C12`, **GC9B72-compatible** 4-wire SPI controller (write-only, no MISO)
- **USB-C Port on PCB**: **Power only** (no USB-to-UART chip, no serial port detected on PC)

### Display & Peripheral GPIO Map (Verified Working)

| Signal | ESP32-S3 GPIO | Notes |
|---|---|---|
| `SPI CLK` | `GPIO 12` | SPI2_HOST, `20 MHz`, `MODE0` |
| `SPI MOSI` | `GPIO 11` | Write-only (`miso = -1`) |
| `DC` | `GPIO 13` | Data/Command |
| `RST` | `GPIO 8` | Active LOW hardware reset |
| `CS` | *None* | **Hard-wired LOW on PCB** (`spics_io_num = -1`) |
| `TE` | `GPIO 15` | Panel tearing effect output (optional) |
| `Backlight` | `GPIO 5` | **Active LOW**, 20 kHz LEDC PWM (`1023`=OFF, `0`=100%) |
| `Button` | `GPIO 38` | Active LOW, external pull-up (**NOT `IO0`!**) |

- **Assembled Case Rotation**: **`MADCTL = 0x60`** (`rotation = 1`, 90° CW from raw `0x00`) so 12 o'clock stands upright.
- **GC9B72 Init Sequence**: Exact verified byte sequence is in [`main/gc9b72.c`](main/gc9b72.c) (sourced from `scottbambrick/esphome-geekmagic-radar-360`).

---

## 2. Serial Backup & `P1` 6-Pin Header (Verified by Multimeter)

`P1` has **no silkscreen labels**. Counting from the **square pad = Pin 1**:

| `P1` Pin | Function | Adapter (`CH340E`) |
|---|---|---|
| `1` (square pad) | **`GND`** | `GND` |
| `2` | **`TX` (`TXD0`, `IO43`)** | `RXD` |
| `3` | **`RX` (`RXD0`, `IO44`)** | `TXD` |
| `4–6` | Unused for 3-wire serial | Power via board USB-C (do **NOT** connect `5V`!) |

- **Download Mode**: The tactile button is `GPIO 38`, **not `IO0`**. To enter download mode, short module `IO0` (on `XH-S3E`/`ESP32-S3-N16R8`, opposite end of the U.FL antenna connector edge) to `GND` while powering on via USB-C.
- **Full 16 MB Stock Backup** *(local only — NEVER commit to GitHub, contains `nvs` Wi-Fi creds!)*:
  - Path: `c:\Testbed\ai_usage_gauge\backup_radar360_16MB.bin`
  - Size: `16,777,216` bytes (`0x1000000`)
  - SHA-256: `c000cf340a096d397b5d865042dbbb676212db916559c6538d199739b8af3166`
- **Stock Partition Table (`0x8000`)**:
  - `nvs`: `0x9000` (24 KB), `otadata`: `0xf000` (8 KB), `phy_init`: `0x11000` (4 KB)
  - `ota_0`: `0x20000` (**5 MB**, stock `radar21en v0.4.42`)
  - `ota_1`: `0x520000` (**5 MB**)
  - `storage`: `0xa20000` (5.88 MB)
- **Clean Public Stock App Image**: `stock/radar360_stock_0.4.42_app.bin` (`1,757,440` bytes, `Checksum: 0xdf valid`, SHA-256 valid, **no `nvs`/Wi-Fi data**).

---

## 3. Critical Gotchas (Do Not Break These!)

1. **Keep `project(radar21en)` in `CMakeLists.txt`**: The stock firmware's `/api/ota` validates `esp_app_desc_t.project_name == "radar21en"` (offset `0x50` in `.bin`).
2. **Single-task SPI access**: Because `CS` is hard-wired LOW on the PCB, calling `gc9b72_set_rotation()` from Core 0 while `render_task` streams pixels on Core 1 corrupts the GC9B72 state and turns the screen black. Always defer `MADCTL` updates via `s_rot_dirty` inside `render_task` (`main/main.c`).
3. **Call `esp_ota_mark_app_valid_cancel_rollback()`** at the top of `app_main()`.
4. **PlatformIO layout**: `platformio.ini` sets `[platformio] src_dir = main` (no `src/` folder). Built with PlatformIO Core `6.2.0`, `espressif32@9.0.0`, ESP-IDF `6.1.1`.
5. **Strict `-Werror=misleading-indentation`**: Keep one statement per `if` line in C files.
6. **GitHub raw CDN cache**: `raw.githubusercontent.com` caches `ota/version.json` for ~5 minutes (`v1.2.0+` appends `?cb=<uptime_sec>` in `github_ota.c`). `api.github.com/repos/.../contents/ota/version.json` with `Accept: application/vnd.github.raw` has 0-second cache if instant polling is ever needed.
7. **Security**: `.gitignore` excludes `backup_*.bin`, `.pio/`, `sdkconfig.radar21en`. Never remove `backup_*.bin` from `.gitignore`.
8. **Hardware RTC**: This board has **no battery-backed RTC**. It relies on Wi-Fi SNTP (`TZ=KST-9`, `pool.ntp.org`, `time.google.com`) or manual `POST /api/time`.

---

## 4. Repository Structure

```text
c:\Testbed\ai_usage_gauge\
├── platformio.ini            # env:radar21en, src_dir = main, 16MB flash, ESP-IDF
├── CMakeLists.txt            # project(radar21en)
├── partitions.csv            # dual-OTA 3MB+3MB custom table (fits inside stock 5MB slots)
├── sdkconfig.defaults        # ESP32-S3, 16MB QIO/80MHz, Octal PSRAM 80MHz, 240MHz CPU
├── catalog.json              # Machine-readable catalog of all archived firmwares
├── HANDOFF.md                # This document
├── README.md                 # Public repo overview
├── main/
│   ├── CMakeLists.txt        # Registers main.c, gc9b72.c, gauge_ui.c, web_ota.c, github_ota.c
│   ├── main.c                # Boot, NVS, KST TZ, button (short=brightness, 4s=AP reset), render_task
│   ├── gc9b72.h / gc9b72.c   # Verified GC9B72 360x360 SPI driver + Active-LOW PWM backlight
│   ├── gauge_ui.h / gauge_ui.c # Active clock face renderer (currently zodiac-bezit v1.3.3)
│   ├── zodiac_bg.h           # 360x360 RGB565 BE spotless 2x-supersampled dial + 3D char shadows
│   ├── christmas_bg.h        # 360x360 RGB565 BE 3D papercraft Christmas dial (retained in repo)
│   ├── font.h                # Compact 5x7 ASCII bitmap font
│   ├── web_ota.h / web_ota.c # Wi-Fi STA/AP, SNTP KST, dark Web UI, Push OTA, JSON APIs
│   └── github_ota.h / github_ota.c # Pull OTA (esp_https_ota + esp_crt_bundle_attach), 6h poll
├── ota/
│   ├── version.json          # Latest Pull OTA manifest (polled by devices)
│   └── firmware.bin          # Latest Pull OTA binary
├── firmwares/                # Permanent named firmware archive (never overwritten)
│   ├── mondaine-sbb-v1.0.0.bin
│   ├── christmas-flat-v1.1.0.bin
│   ├── christmas-3d-v1.2.0.bin
│   ├── zodiac-bezit-v1.3.0.bin
│   ├── zodiac-bezit-v1.3.1.bin
│   ├── zodiac-bezit-v1.3.2.bin
│   └── zodiac-bezit-v1.3.3.bin
├── stock/
│   ├── README.md
│   └── radar360_stock_0.4.42_app.bin
└── tools/
    ├── publish_ota.ps1       # Bump version, build, archive, update catalog/ota, commit & push
    ├── flash_ota.ps1         # Local Push OTA helper
    └── push_usage.ps1        # Legacy AI usage JSON pusher
```

---

## 5. Archived Firmware Catalog (`firmwares/` & `stock/`)

| Name | Version | Description | File |
|---|---|---|---|
| `stock-radar360` | `0.4.42` | Original GeekMagic Radar 360 (aircraft radar, no NVS) | `stock/radar360_stock_0.4.42_app.bin` |
| `mondaine-sbb` | `1.0.0` | Mondaine `SBB CFF FFS` Swiss Railway Clock (`Stop2Go`) + GitHub Pull OTA | `firmwares/mondaine-sbb-v1.0.0.bin` |
| `christmas-flat` | `1.1.0` | Pastel mint flat Christmas clock + falling snow | `firmwares/christmas-flat-v1.1.0.bin` |
| `christmas-3d` | `1.2.0` | 3D papercraft Christmas clock, 4 bobbing chars, layered snow, sparkles, `?cb=` | `firmwares/christmas-3d-v1.2.0.bin` |
| `zodiac-bezit` | `1.3.0` | Centered zodiac dial, 24h rotating real 12 constellations, lit yellow-window house | `firmwares/zodiac-bezit-v1.3.0.bin` |
| `zodiac-bezit` | `1.3.1` | Larger 24h rising/setting constellations (2–3 visible at once), dot/needle cleanup | `firmwares/zodiac-bezit-v1.3.1.bin` |
| `zodiac-bezit` | `1.3.2` | House moved left (clear of hands), longer/bolder 3D hands, 14 rotating bg stars | `firmwares/zodiac-bezit-v1.3.2.bin` |
| `zodiac-bezit` | `1.3.3` | **Current**: spotless 2× supersampled dial, 3D char shadows, crisp overhanging pitched-roof house with 4-pane lit yellow window | `firmwares/zodiac-bezit-v1.3.3.bin` |

---

## 6. Device Web UI & HTTP API

Open `http://<device-ip>/` (currently `http://192.168.0.53/`).

| Method & Path | Purpose | Payload / Notes |
|---|---|---|
| `GET /` | Dark-mode Web UI | Time sync, brightness, brand text, Wi-Fi config, Pull OTA check/URL, Push OTA upload |
| `GET /api/status` | Device telemetry | Returns JSON: `version`, `remote_version`, `ota_status`, `ota_url`, `brightness`, `rotation`, `brand`, `subbrand`, `ip`, `ap`, `demo` |
| `POST /api/time` | Manual time sync | `{"epoch": <unix_utc_seconds>}` |
| `POST /api/usage` | Display settings | Optional keys: `brightness` (`5..100`), `rotation` (`0..3`), `brand`, `subbrand`, `session`, `week`, `demo` |
| `POST /api/wifi` | Save Wi-Fi & reboot | `{"ssid": "...", "pass": "..."}` (persisted in NVS namespace `ai_gauge`) |
| `POST /api/ota` | Local Push OTA | Raw `application/octet-stream` `.bin` body → writes inactive OTA slot → reboots |
| `POST /api/ota/check` | Trigger GitHub Pull OTA | Async checks `ota_url`, updates via `esp_https_ota()` if `remote > APP_VERSION` |
| `POST /api/ota/url` | Save custom manifest URL | `{"url": "https://..."}` (persisted in NVS key `ota_url`) |

### Physical Button (`GPIO 38`)
- **Short press** (`>= 40 ms`): cycles brightness `100% → 65% → 30% → 10%`
- **Long press** (`>= 4 s`): clears saved Wi-Fi credentials from NVS and reboots into SoftAP `AI-Gauge-Setup`

---

## 7. Common Commands (Windows PowerShell)

### Build only
```powershell
pio run -d c:\Testbed\ai_usage_gauge
```

### Build + Archive + Update `catalog.json` + Update `ota/` + Push to GitHub
```powershell
.\tools\publish_ota.ps1 -Name "my-theme" -Version "1.4.0" -Title "내 새 테마" -Notes "Description"
```

### Instant Local Push OTA (switch to any archived or stock firmware)
```powershell
curl.exe -X POST "http://192.168.0.53/api/ota" `
  -H "Content-Type: application/octet-stream" `
  --data-binary "@c:\Testbed\ai_usage_gauge\firmwares\mondaine-sbb-v1.0.0.bin"
```

### Full 16 MB Serial Restore (only if bricked; requires `CH340E` on `P1` + `IO0`→`GND` at boot)
```powershell
python -m esptool --chip esp32s3 --port COM3 --baud 921600 --before no-reset write-flash 0x0 c:\Testbed\ai_usage_gauge\backup_radar360_16MB.bin
```

---

## 8. Good Next-Step Ideas
1. **In-UI Theme Switcher**: Have `GET /` fetch `catalog.json` from GitHub so users can switch between `mondaine-sbb`, `christmas-3d`, `zodiac-bezit`, and `stock-radar360` with one click.
2. **Switchable Clock Faces in One Binary**: Since Flash is 16 MB (each 360×360 RGB565 background is only ~259 KB), store multiple dials and toggle via button or Web UI.
3. **Zero-cache Pull OTA**: Poll GitHub Contents API (`api.github.com` + `Accept: application/vnd.github.raw`) instead of `raw.githubusercontent.com` to avoid the 5-minute CDN lag.
4. **Dormaeng Santa Theme**: Turn the generated `dormaeng_santa` artwork into a clock face (`dormaeng-santa-v1.4.0`).
5. **PC Uptime / AI Usage Overlay**: Send live Windows uptime or AI quota metrics to `/api/usage`.
