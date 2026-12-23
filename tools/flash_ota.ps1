param(
    [Parameter(Mandatory=$true)]
    [string]$DeviceIp,
    [string]$BinPath = "$PSScriptRoot\..\.pio\build\radar21en\firmware.bin"
)

if (-not (Test-Path $BinPath)) {
    Write-Error "Firmware binary not found: $BinPath (run 'pio run' first)"
    exit 1
}

Write-Host "Uploading $BinPath -> http://$DeviceIp/api/ota ..." -ForegroundColor Cyan
curl.exe -i -X POST "http://$DeviceIp/api/ota" `
    -H "Content-Type: application/octet-stream" `
    --data-binary "@$BinPath"
