# Stock Radar 360 App Binary (`v0.4.42`)

Clean `ota_0` application image extracted from the original GeekMagic Radar 360 (`radar21en`) 16MB flash dump (`0x20000`, `1,757,440` bytes).
Contains **no** `nvs`, Wi-Fi credentials, or personal data.

## Restore wirelessly anytime
Upload `radar360_stock_0.4.42_app.bin` through the clock's Web UI (**Push OTA**), or run:
```powershell
curl.exe -X POST "http://<device-ip>/api/ota" `
  -H "Content-Type: application/octet-stream" `
  --data-binary "@stock\radar360_stock_0.4.42_app.bin"
```
