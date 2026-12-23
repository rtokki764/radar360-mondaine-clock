param(
    [Parameter(Mandatory=$true)]
    [string]$Name,
    [Parameter(Mandatory=$true)]
    [string]$Version,
    [string]$Title = "",
    [string]$Notes = "OTA release $Name v$Version"
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$Header = Join-Path $Root "main\github_ota.h"
$BinSrc = Join-Path $Root ".pio\build\radar21en\firmware.bin"
$OtaDir = Join-Path $Root "ota"
$FwDir = Join-Path $Root "firmwares"
$BinDst = Join-Path $OtaDir "firmware.bin"
$ArchiveName = "$Name-v$Version.bin"
$ArchiveDst = Join-Path $FwDir $ArchiveName
$Manifest = Join-Path $OtaDir "version.json"
$CatalogPath = Join-Path $Root "catalog.json"
$BaseUrl = "https://raw.githubusercontent.com/rtokki764/radar360-mondaine-clock/main"

if (-not $Title) { $Title = "$Name v$Version" }

# 1. Update APP_VERSION in main/github_ota.h
$content = Get-Content $Header -Raw
$updated = $content -replace '#define APP_VERSION "[^"]+"', "#define APP_VERSION `"$Version`""
Set-Content -Path $Header -Value $updated -NoNewline

# 2. Build firmware
Write-Host "Building $Name v$Version ..." -ForegroundColor Cyan
pio run -d $Root
if ($LASTEXITCODE -ne 0) { throw "PlatformIO build failed" }

# 3. Copy firmware.bin to BOTH ota/firmware.bin (latest Pull OTA) AND firmwares/<Name>-v<Version>.bin (archive)
New-Item -ItemType Directory -Force -Path $OtaDir, $FwDir | Out-Null
Copy-Item -Force $BinSrc $BinDst
Copy-Item -Force $BinSrc $ArchiveDst

# 4. Update ota/version.json
$manifestObj = @{
    name    = $Name
    version = $Version
    title   = $Title
    url     = "$BaseUrl/ota/firmware.bin"
    notes   = $Notes
} | ConvertTo-Json
Set-Content -Path $Manifest -Value $manifestObj -Encoding UTF8

# 5. Append/update catalog.json
$catalog = @()
if (Test-Path $CatalogPath) {
    $catalog = @(Get-Content $CatalogPath -Raw -Encoding UTF8 | ConvertFrom-Json)
}
$catalog = @($catalog | Where-Object { -not ($_.name -eq $Name -and $_.version -eq $Version) })
$catalog += [pscustomobject]@{
    name    = $Name
    version = $Version
    title   = $Title
    file    = "firmwares/$ArchiveName"
    url     = "$BaseUrl/firmwares/$ArchiveName"
    notes   = $Notes
}
$catalog | ConvertTo-Json -Depth 5 | Set-Content -Path $CatalogPath -Encoding UTF8

# 6. Commit & push to GitHub
Write-Host "Publishing $ArchiveName to GitHub ..." -ForegroundColor Cyan
git -C $Root add main/github_ota.h ota/version.json ota/firmware.bin "firmwares/$ArchiveName" catalog.json
git -C $Root commit -m "release($Name): v$Version - $Notes"
git -C $Root push origin main

Write-Host "Done! Archived at firmwares/$ArchiveName and published as latest OTA v$Version." -ForegroundColor Green
