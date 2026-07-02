param(
  [int]$Port = 3012,
  [string]$ApiKey = "YOUR_SECURE_KEY",
  [string]$AdminUser = "admin",
  [string]$AdminPass = "admin123",
  [string]$DeviceId = "EWS-DUMMY-SHIFT-001",
  [string]$Name = "DUMMY EXTENSO",
  [string]$Village = "Lokal",
  [double]$Lat = -7.383244,
  [double]$Lon = 109.725575,
  [int]$IntervalMs = 1000,
  [int]$DurationSec = 0,
  [double]$AmplitudeCm = 8.0,
  [double]$SpeedCmPerSec = 0.05,
  [double]$SoilBase = 35.0,
  [double]$SoilAmp = 6.0
)

$base = "http://127.0.0.1:$Port"

function New-BasicAuthHeader([string]$user, [string]$pass) {
  $bytes = [Text.Encoding]::ASCII.GetBytes("$user`:$pass")
  $b64 = [Convert]::ToBase64String($bytes)
  return @{ Authorization = "Basic $b64" }
}

function Ensure-Device([string]$deviceId) {
  $devices = Invoke-RestMethod -Uri "$base/api/v1/devices" -Method Get -TimeoutSec 5
  $exists = $false
  foreach ($d in $devices) {
    if ($d.device_id -eq $deviceId) { $exists = $true; break }
  }
  if ($exists) { return }

  $body = @{
    device_id    = $DeviceId
    name         = $Name
    village      = $Village
    lat          = $Lat
    lon          = $Lon
    sensor_types = "Soil, Vibration, Shift, Extensometer"
    description  = "Dummy generator for monitor pergeseran tanah"
  } | ConvertTo-Json -Compress

  $hdr = New-BasicAuthHeader $AdminUser $AdminPass
  Invoke-RestMethod -Uri "$base/api/v1/devices" -Method Post -Headers $hdr -ContentType "application/json" -Body $body -TimeoutSec 8 | Out-Null
}

Ensure-Device $DeviceId

$start = Get-Date
$i = 0

while ($true) {
  $elapsed = (Get-Date) - $start
  if ($DurationSec -gt 0 -and $elapsed.TotalSeconds -ge $DurationSec) { break }

  $t = $elapsed.TotalSeconds
  $distance = $AmplitudeCm * [Math]::Sin(($t / 12.0) * 2.0 * [Math]::PI) + ($SpeedCmPerSec * $t)
  $soil = $SoilBase + $SoilAmp * [Math]::Sin(($t / 40.0) * 2.0 * [Math]::PI)
  $soil = [Math]::Max(0.0, [Math]::Min(100.0, $soil))

  $rand = Get-Random -Minimum 0 -Maximum 100
  $vib = 0
  if ($rand -lt 6) { $vib = Get-Random -Minimum 10 -Maximum 90 }

  $payload = @{
    device_id      = $DeviceId
    lat            = $Lat
    lon            = $Lon
    soil_moisture  = [Math]::Round($soil, 1)
    vibration      = $vib
    distance_cm    = [Math]::Round($distance, 2)
  } | ConvertTo-Json -Compress

  $headers = @{ "X-API-KEY" = $ApiKey }
  try {
    Invoke-RestMethod -Uri "$base/api/v1/telemetry" -Method Post -Headers $headers -ContentType "application/json" -Body $payload -TimeoutSec 8 | Out-Null
    $i++
    Write-Host "sent#$i distance_cm=$([Math]::Round($distance,2)) soil=$([Math]::Round($soil,1)) vib=$vib"
  } catch {
    Write-Host "send failed: $($_.Exception.Message)"
  }

  Start-Sleep -Milliseconds $IntervalMs
}

