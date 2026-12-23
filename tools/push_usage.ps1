param(
    [Parameter(Mandatory=$true)]
    [string]$DeviceIp,
    [double]$Session = 32,
    [double]$Week = 18,
    [string]$Brand = "",
    [string]$Subbrand = ""
)

$payload = @{
    session = $Session
    week    = $Week
    demo    = $false
}
if ($Brand)    { $payload.brand = $Brand }
if ($Subbrand) { $payload.subbrand = $Subbrand }

$json = $payload | ConvertTo-Json -Compress
Invoke-RestMethod -Uri "http://$DeviceIp/api/usage" -Method Post -ContentType "application/json" -Body $json | ConvertTo-Json
