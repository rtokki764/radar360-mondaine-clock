# Radar 360 — Custom Firmware Library & GitHub Pull OTA

Custom ESP-IDF clock firmwares for the **GeekMagic Radar 360 (RD03)** — ESP32-S3R8, 16MB Flash, 8MB Octal PSRAM, 2.1" 360×360 GC9B72 SPI display.

## Saved Firmware Library (`firmwares/` & `stock/`)

Every release is archived with its own readable filename so you can switch back and reuse any design anytime (listed in [catalog.json](catalog.json)):

| Name | Version | Description | File |
|---|---|---|---|
| `stock-radar360` | `0.4.42` | 순정 Radar 360 (항공기 레이더, no NVS) | `stock/radar360_stock_0.4.42_app.bin` |
| `mondaine-sbb` | `1.0.0` | 몬데인 `SBB CFF FFS` 스위스 철도 시계 (`Stop2Go`) | `firmwares/mondaine-sbb-v1.0.0.bin` |
| `christmas-flat` | `1.1.0` | 크리스마스 시계 (플랫 일러스트 + 눈송이) | `firmwares/christmas-flat-v1.1.0.bin` |
| `christmas-3d` | `1.2.0` | 3D 페이퍼크래프트 크리스마스 시계 (캐릭터 들썩임 + 다층 눈 + 별빛) | `firmwares/christmas-3d-v1.2.0.bin` |

## Publish a new named firmware
```powershell
.\tools\publish_ota.ps1 -Name "dormaeng-santa" -Version "1.3.0" -Title "도르맹이 산타 시계" -Notes "New theme"
```
This bumps `APP_VERSION`, builds the binary, saves a permanent copy to `firmwares/<Name>-v<Version>.bin`, updates `catalog.json` and `ota/version.json`, and pushes to GitHub.

## Switch to any archived firmware wirelessly
Upload any `.bin` from `firmwares/` or `stock/` in the clock's Web UI (`http://<device-ip>/` → **수동 무선 OTA 업로드**), or run:
```powershell
curl.exe -X POST "http://<device-ip>/api/ota" `
  -H "Content-Type: application/octet-stream" `
  --data-binary "@firmwares\mondaine-sbb-v1.0.0.bin"
```
