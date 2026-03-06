# PROMPT: Modern Industrial EWS Backend & Dashboard

**Role:** Senior IoT & Fullstack Engineer
**Task:** Build a high-performance Early Warning System (EWS) backend and visualization configuration.

**Technical Stack:**
1. **Backend:** Golang (Standard Library or Gin Framework).
2. **Database:** PostgreSQL (Optimized for time-series data).
3. **Visualization:** Grafana with Geomap Panel (OpenStreetMap).
4. **Hardware Interface:** HTTP API for ESP32/ESP8266.

**Industrial Design Requirements:**
* **Visual Aesthetic:** Dark Command Center theme. Deep charcoal backgrounds (#121212), Monospace fonts (JetBrains Mono/Inter).
* **Color Accents:** Safety Yellow (#FFD700) for warnings, Vivid Red (#FF0000) for danger, Neon Cyan (#00FFFF) for stable data.
* **Dashboard Elements:** Sharp borders, glowing numeric stats, and clean grid layouts.

**Requirements for Go Code:**
1. **API Endpoints:**
   - `POST /api/v1/telemetry`: Accepts JSON (device_id, lat, lon, water_level, vibration, battery).
   - `POST /api/v1/alert`: Immediate priority endpoint for threshold breaches.
2. **Database Schema:** Create a PostgreSQL schema optimized for sensor history.
3. **Security:** Implement a simple API Key header validation (`X-API-KEY`).
4. **Concurrency:** Use Goroutines for non-blocking database writes.

**Requirements for Grafana (Geomap):**
- Provide a SQL query for the Geomap panel that maps `latitude` and `longitude`.
- Set up dynamic point coloring: Green (Safe), Yellow (Warning), Red (Critical).

**Output:** Provide a clean `main.go`, `database.sql`, and a JSON model or step-by-step guide for the Grafana dashboard.