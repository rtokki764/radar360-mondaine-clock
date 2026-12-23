param(
    [Parameter(Mandatory=$true)]
    [string]$Version,
    [string]$Notes = "OTA release $Version"
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$Header = Join-Path $Root "main\github_ota.h"
$BinSrc = Join-Path $Root ".pio\build\radar21en\firmware.bin"
$OtaDir = Join-Path $Root "ota"
$BinDst = Join-Path $OtaDir "firmware.bin"
$Manifest = Join-Path $OtaDir "version.json"

# 1. Update APP_VERSION in main/github_ota.h
$content = Get-Content $Header -Raw
$updated = $content -replace '#define APP_VERSION "[^"]+"', "#define APP_VERSION `"$Version`""
Set-Content -Path $Header -Value $updated -NoNewline

# 2. Build firmware
Write-Host "Building firmware v$Version ..." -ForegroundColor Cyan
pio run -d $Root
if ($LASTEXITCODE -ne 0) { throw "PlatformIO build failed" }

# 3. Copy firmware.bin & update ota/version.json
New-Item -ItemType Directory -Force -Path $OtaDir | Out-Null
Copy-Item -Force $BinSrc $BinDst
$json = @{
    version = $Version
    url     = "https://raw.githubusercontent.com/rtokki764/radar360-mondaine-clock/main/ota/firmware.bin"
    notes   = $Notes
} | ConvertTo-Json
Set-Content -Path $Manifest -Value $json

# 4. Commit & push to GitHub
Write-Host "Publishing v$Version to GitHub ..." -ForegroundColor Cyan
git -C $Root add main/github_ota.h ota/version.json ota/firmware.bin
git -C $Root commit -m "release: v$Version - $Notes"
git -C $Root push origin main

Write-Host "Done! Devices will auto-update to v$Version on next check." -ForegroundColor Green
