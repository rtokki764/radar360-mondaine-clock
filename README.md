# Radar 360 — Mondaine Swiss Railway Clock (GitHub Pull OTA)

Custom ESP-IDF firmware for the **GeekMagic Radar 360 (RD03)** — ESP32-S3R8, 16MB Flash, 8MB Octal PSRAM, 2.1" 360×360 GC9B72 SPI display.

## Features
- **Mondaine `SBB CFF FFS` Swiss Railway Clock** with warm ivory dial, crisp black batons, tapered hands, and iconic red lollipop second hand
- **Authentic `Stop2Go` movement**: 58.5s sweep + 1.5s pause at 12 o'clock before minute snap
- **SNTP KST (`UTC+9`) auto-sync** when connected to Wi-Fi + offline browser time sync (`/api/time`)
- **GitHub Pull OTA** (`esp_https_ota`): checks `ota/version.json` automatically on Wi-Fi connect and every 6 hours
- **Local Push OTA** (`/api/ota`): instant wireless flashing from browser or `curl.exe`
- **Button (`GPIO 38`)**: short press cycles brightness, long press (4s) resets Wi-Fi to `AI-Gauge-Setup`

## Publish a new OTA release
```powershell
.\tools\publish_ota.ps1 -Version "1.0.1" -Notes "Updated dial font"
```
This bumps `APP_VERSION`, builds `firmware.bin`, updates `ota/version.json`, and pushes to GitHub. All connected clocks will automatically pull and install the update.
