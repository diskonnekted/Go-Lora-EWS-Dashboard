# Go-Lora-EWS-Dashboard

Early Warning System (EWS) Dashboard built with Go (Backend) and Vanilla JS/Leaflet (Frontend). Designed for monitoring Water Level and Landslide sensors in Banjarnegara.

## Features
- **Real-time Monitoring**: Visualizes sensor data (Water Level, Vibration, Tilt) on an interactive map.
- **Context-Aware Icons**: Dynamically changes markers based on sensor type (Flood/Landslide) and status (Safe/Warning/Critical).
- **Admin Panel**: Manage registered devices and view their status.
- **REST API**: Backend API for receiving telemetry data from ESP32/ESP8266 devices.
- **LoRa Ready**: Planned integration for LoRa-based sensors (see `LORA_INTEGRATION_PLAN.md`).

## Tech Stack
- **Backend**: Go (Golang) with Gin Framework
- **Database**: SQLite / PostgreSQL
- **Frontend**: HTML5, CSS3, JavaScript (Leaflet.js, Chart.js)
- **Hardware**: ESP32, ESP8266, LoRa (Heltec/TTGO)

## Setup
1. Clone repository
2. Run `go mod tidy`
3. Run `go run main.go`
4. Access dashboard at `http://localhost:9999`

## License
MIT
