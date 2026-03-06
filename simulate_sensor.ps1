# Script to simulate ESP32 sensor data
# Sends random telemetry to the Go backend

$serverUrl = "http://localhost:8090/api/v1/telemetry"
$apiKey = "YOUR_SECURE_KEY"
$deviceId = "SIM-001"

# Banjarnegara Coordinates
$baseLat = -7.40
$baseLon = 109.70

Write-Host "Starting simulation... Press Ctrl+C to stop."

while ($true) {
    # Randomize data slightly
    $lat = $baseLat + ((Get-Random -Minimum -100 -Maximum 100) / 10000.0)
    $lon = $baseLon + ((Get-Random -Minimum -100 -Maximum 100) / 10000.0)
    $water = Get-Random -Minimum 100 -Maximum 900
    $vibration = Get-Random -Minimum 0 -Maximum 500
    $battery = Get-Random -Minimum 80 -Maximum 100

    $payload = @{
        device_id = $deviceId
        lat = $lat
        lon = $lon
        water_level = $water
        vibration = $vibration
        battery = $battery
    } | ConvertTo-Json

    try {
        $response = Invoke-RestMethod -Uri $serverUrl -Method Post -Headers @{ "X-API-KEY" = $apiKey } -Body $payload -ContentType "application/json"
        Write-Host "Sent: Water=$water, Vib=$vibration - Response: $($response.status)"
    } catch {
        Write-Host "Error sending data: $_"
    }

    Start-Sleep -Seconds 2
}
