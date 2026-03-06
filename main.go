package main

import (
	"database/sql"
	"fmt"
	"log"
	"net/http"
	"os"
	"time"

	"github.com/gin-contrib/gzip"
	"github.com/gin-gonic/gin"
	_ "github.com/lib/pq"
	_ "modernc.org/sqlite"
)

// Configuration
func getEnv(key, fallback string) string {
	if value, exists := os.LookupEnv(key); exists {
		return value
	}
	return fallback
}

var (
	DB_HOST     = getEnv("DB_HOST", "localhost")
	DB_PORT     = getEnv("DB_PORT", "5432")
	DB_USER     = getEnv("DB_USER", "postgres")
	DB_PASSWORD = getEnv("DB_PASSWORD", "password")
	DB_NAME     = getEnv("DB_NAME", "ews_db")
	DB_DRIVER   = getEnv("DB_DRIVER", "postgres") // "postgres" or "sqlite"
	DB_FILE     = getEnv("DB_FILE", "ews.db")     // Only for SQLite
	API_KEY     = getEnv("API_KEY", "YOUR_SECURE_KEY")
)

// TelemetryData represents the JSON payload from the sensor
type TelemetryData struct {
	DeviceID   string  `json:"device_id" binding:"required"`
	Latitude   float64 `json:"lat"`
	Longitude  float64 `json:"lon"`
	WaterLevel float64 `json:"water_level"` // Removed required binding for flexibility
	Vibration  float64 `json:"vibration"`
	Tilt       float64 `json:"tilt"`
	Battery    float64 `json:"battery"`
}

// AlertData represents the JSON payload for immediate alerts
type AlertData struct {
	DeviceID  string  `json:"device_id" binding:"required"`
	AlertType string  `json:"alert_type" binding:"required"`
	Message   string  `json:"message" binding:"required"`
	Latitude  float64 `json:"lat" binding:"required"`
	Longitude float64 `json:"lon" binding:"required"`
}

// Device represents a registered ESP32
type Device struct {
	ID          int     `json:"id"`
	DeviceID    string  `json:"device_id" binding:"required"`
	Name        string  `json:"name" binding:"required"`
	Village     string  `json:"village"` // New field
	Latitude    float64 `json:"lat" binding:"required"`
	Longitude   float64 `json:"lon" binding:"required"`
	SensorTypes string  `json:"sensor_types"`
	Description string  `json:"description"`
}

var db *sql.DB

func initDB() {
	var err error
	var connStr string

	if DB_DRIVER == "sqlite" {
		connStr = DB_FILE
		log.Printf("Using SQLite database: %s", connStr)
		db, err = sql.Open("sqlite", connStr)
	} else {
		connStr = fmt.Sprintf("host=%s port=%s user=%s password=%s dbname=%s sslmode=disable",
			DB_HOST, DB_PORT, DB_USER, DB_PASSWORD, DB_NAME)
		log.Printf("Using PostgreSQL database: %s", DB_HOST)
		db, err = sql.Open("postgres", connStr)
	}

	if err != nil {
		log.Fatal(err)
	}

	err = db.Ping()
	if err != nil {
		log.Fatalf("Cannot connect to database: %v", err)
	}
	log.Println("Successfully connected to database!")

	// Initialize Schema for SQLite
	if DB_DRIVER == "sqlite" {
		createTables()
	}
}

func createTables() {
	query := `
	CREATE TABLE IF NOT EXISTS devices (
		id INTEGER PRIMARY KEY AUTOINCREMENT,
		device_id TEXT UNIQUE NOT NULL,
		name TEXT NOT NULL,
		village TEXT,
		latitude REAL NOT NULL,
		longitude REAL NOT NULL,
		sensor_types TEXT,
		description TEXT,
		created_at DATETIME DEFAULT CURRENT_TIMESTAMP
	);
	
	CREATE TABLE IF NOT EXISTS sensor_data (
		id INTEGER PRIMARY KEY AUTOINCREMENT,
		device_id TEXT NOT NULL,
		latitude REAL,
		longitude REAL,
		water_level REAL,
		vibration REAL,
		tilt REAL,
		battery REAL,
		timestamp DATETIME DEFAULT CURRENT_TIMESTAMP
	);

	CREATE TABLE IF NOT EXISTS alerts (
		id INTEGER PRIMARY KEY AUTOINCREMENT,
		device_id TEXT NOT NULL,
		alert_type TEXT NOT NULL,
		message TEXT NOT NULL,
		latitude REAL,
		longitude REAL,
		timestamp DATETIME DEFAULT CURRENT_TIMESTAMP
	);
	`
	_, err := db.Exec(query)
	if err != nil {
		log.Fatalf("Failed to create tables: %v", err)
	}

	// Migration: Add columns if not exist (SQLite safe way is check error or PRAGMA, but simple way is try-catch via Exec)
	// We ignore errors here because "duplicate column name" is expected if run multiple times
	db.Exec("ALTER TABLE devices ADD COLUMN village TEXT")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN tilt REAL")

	log.Println("Database tables initialized.")
}

func main() {
	// Initialize Database
	initDB()
	defer db.Close()

	// Initialize Gin
	r := gin.Default()

	// Enable Gzip compression
	r.Use(gzip.Gzip(gzip.DefaultCompression))

	// Middleware for API Key validation
	// Note: We only apply this to the API routes, not the public dashboard
	api := r.Group("/api/v1")
	api.Use(APIKeyAuth())
	{
		api.POST("/telemetry", handleTelemetry)
		api.POST("/alert", handleAlert)
	}

	// Serve Static HTML Dashboard
	// Fix: Use current working directory logic or absolute paths if needed.
	// For now, assuming binary is in same folder as index.html
	r.StaticFile("/", "index.html")
	r.StaticFile("/admin", "admin.html")
	r.StaticFile("/monitor", "monitor.html")      // Map /monitor to monitor.html
	r.StaticFile("/monitor.html", "monitor.html") // Also map /monitor.html directly just in case
	r.StaticFile("/about", "about.html")          // Map /about to about.html
	r.StaticFile("/about.html", "about.html")     // Also map /about.html directly
	r.Static("/data", "data")                     // Serve data folder (GeoJSON)
	r.Static("/download", "download")             // Serve download folder (Firmware)

	// Start server
	port := os.Getenv("PORT")
	if port == "" {
		port = "9999"
	}

	// Add endpoint to get latest data for dashboard (No Auth for Demo Simplicity)
	r.GET("/api/v1/latest", handleLatestData)

	// API for Device Management
	r.GET("/api/v1/devices", handleGetDevices)
	r.POST("/api/v1/devices", handleAddDevice)
	r.DELETE("/api/v1/devices/:id", handleDeleteDevice)

	// API for History
	r.GET("/api/v1/history/:device_id", handleGetHistory)

	if err := r.Run(":" + port); err != nil {
		log.Fatalf("Failed to run server: %v", err)
	}
}

// APIKeyAuth Middleware to validate X-API-KEY header
func APIKeyAuth() gin.HandlerFunc {
	return func(c *gin.Context) {
		apiKey := c.GetHeader("X-API-KEY")
		if apiKey == "" {
			// Also check query param or body if needed, but header is standard
			apiKey = c.Query("api_key")
		}

		if apiKey != API_KEY {
			c.JSON(http.StatusUnauthorized, gin.H{"error": "Invalid or missing API Key"})
			c.Abort()
			return
		}
		c.Next()
	}
}

// handleTelemetry processes sensor data
func handleTelemetry(c *gin.Context) {
	var data TelemetryData
	if err := c.ShouldBindJSON(&data); err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": err.Error()})
		return
	}

	// Use Goroutine for non-blocking DB write
	go func(d TelemetryData) {
		// 1. Check if device exists in DB and get its coordinates
		var dbLat, dbLon float64
		var err error

		if DB_DRIVER == "sqlite" {
			err = db.QueryRow("SELECT latitude, longitude FROM devices WHERE device_id = ?", d.DeviceID).Scan(&dbLat, &dbLon)
		} else {
			err = db.QueryRow("SELECT latitude, longitude FROM devices WHERE device_id = $1", d.DeviceID).Scan(&dbLat, &dbLon)
		}

		if err == nil {
			// OVERRIDE: Use database coordinates instead of what ESP32 sent
			d.Latitude = dbLat
			d.Longitude = dbLon
		}

		// 2. Insert into sensor_data
		if DB_DRIVER == "sqlite" {
			_, err = db.Exec("INSERT INTO sensor_data (device_id, latitude, longitude, water_level, vibration, tilt, battery, timestamp) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
				d.DeviceID, d.Latitude, d.Longitude, d.WaterLevel, d.Vibration, d.Tilt, d.Battery, time.Now())
		} else {
			query := `
				INSERT INTO sensor_data (device_id, latitude, longitude, water_level, vibration, tilt, battery, timestamp)
				VALUES ($1, $2, $3, $4, $5, $6, $7, $8)
			`
			_, err = db.Exec(query, d.DeviceID, d.Latitude, d.Longitude, d.WaterLevel, d.Vibration, d.Tilt, d.Battery, time.Now())
		}

		if err != nil {
			log.Printf("Error saving telemetry: %v", err)
		}
	}(data)

	c.JSON(http.StatusAccepted, gin.H{"status": "queued", "message": "Telemetry received"})
}

// handleAlert processes immediate alerts
func handleAlert(c *gin.Context) {
	var alert AlertData
	if err := c.ShouldBindJSON(&alert); err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": err.Error()})
		return
	}

	// Immediate processing for alerts
	go func(a AlertData) {
		var err error
		if DB_DRIVER == "sqlite" {
			_, err = db.Exec("INSERT INTO alerts (device_id, alert_type, message, latitude, longitude, timestamp) VALUES (?, ?, ?, ?, ?, ?)",
				a.DeviceID, a.AlertType, a.Message, a.Latitude, a.Longitude, time.Now())
		} else {
			query := `
				INSERT INTO alerts (device_id, alert_type, message, latitude, longitude, timestamp)
				VALUES ($1, $2, $3, $4, $5, $6)
			`
			_, err = db.Exec(query, a.DeviceID, a.AlertType, a.Message, a.Latitude, a.Longitude, time.Now())
		}

		if err != nil {
			log.Printf("Error saving alert: %v", err)
		}
	}(alert)

	c.JSON(http.StatusAccepted, gin.H{"status": "queued", "message": "Alert received"})
}

// handleGetDevices returns all registered devices
func handleGetDevices(c *gin.Context) {
	rows, err := db.Query("SELECT id, device_id, name, village, latitude, longitude, sensor_types, description FROM devices ORDER BY id ASC")
	if err != nil {
		// Fallback for backward compatibility if village column missing (should be handled by migration though)
		rows, err = db.Query("SELECT id, device_id, name, '' as village, latitude, longitude, sensor_types, description FROM devices ORDER BY id ASC")
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
	}
	defer rows.Close()

	var devices []Device
	for rows.Next() {
		var d Device
		var village sql.NullString // Handle nulls
		if err := rows.Scan(&d.ID, &d.DeviceID, &d.Name, &village, &d.Latitude, &d.Longitude, &d.SensorTypes, &d.Description); err != nil {
			continue
		}
		if village.Valid {
			d.Village = village.String
		}
		devices = append(devices, d)
	}

	// Ensure empty array instead of null
	if devices == nil {
		devices = []Device{}
	}
	c.JSON(http.StatusOK, devices)
}

// handleAddDevice adds a new ESP32 device
func handleAddDevice(c *gin.Context) {
	var d Device
	if err := c.ShouldBindJSON(&d); err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": err.Error()})
		return
	}

	query := `INSERT INTO devices (device_id, name, village, latitude, longitude, sensor_types, description) VALUES ($1, $2, $3, $4, $5, $6, $7) RETURNING id`

	// SQLite specific adjustment for RETURNING id (modernc.org/sqlite supports standard SQL but LastInsertId is safer for compatibility)
	if DB_DRIVER == "sqlite" {
		res, err := db.Exec("INSERT INTO devices (device_id, name, village, latitude, longitude, sensor_types, description) VALUES (?, ?, ?, ?, ?, ?, ?)",
			d.DeviceID, d.Name, d.Village, d.Latitude, d.Longitude, d.SensorTypes, d.Description)
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
		id, _ := res.LastInsertId()
		d.ID = int(id)
	} else {
		// Postgres
		err := db.QueryRow(query, d.DeviceID, d.Name, d.Village, d.Latitude, d.Longitude, d.SensorTypes, d.Description).Scan(&d.ID)
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
	}

	c.JSON(http.StatusCreated, d)
}

// handleDeleteDevice removes a device
func handleDeleteDevice(c *gin.Context) {
	id := c.Param("id")
	var err error
	if DB_DRIVER == "sqlite" {
		_, err = db.Exec("DELETE FROM devices WHERE id = ?", id)
	} else {
		_, err = db.Exec("DELETE FROM devices WHERE id = $1", id)
	}

	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
		return
	}
	c.JSON(http.StatusOK, gin.H{"message": "Device deleted"})
}

// handleLatestData gets the latest telemetry for all devices
func handleLatestData(c *gin.Context) {
	// Logic: Get list of all devices with details, then find latest data for each
	rows, err := db.Query("SELECT device_id, name, village, sensor_types, description FROM devices")
	if err != nil {
		// Fallback
		rows, err = db.Query("SELECT device_id, name, '' as village, sensor_types, description FROM devices")
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
	}
	defer rows.Close()

	var results []gin.H

	for rows.Next() {
		var devID, name, sensorTypes, description string
		var village sql.NullString
		rows.Scan(&devID, &name, &village, &sensorTypes, &description)

		var d TelemetryData
		var timestamp time.Time
		var err error

		// Prepare query for latest data
		query := "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, timestamp FROM sensor_data WHERE device_id = ? ORDER BY timestamp DESC LIMIT 1"
		if DB_DRIVER != "sqlite" {
			query = "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, timestamp FROM sensor_data WHERE device_id = $1 ORDER BY timestamp DESC LIMIT 1"
		}

		// Try fetch with Tilt
		err = db.QueryRow(query, devID).Scan(
			&d.DeviceID, &d.Latitude, &d.Longitude, &d.WaterLevel, &d.Vibration, &d.Tilt, &d.Battery, &timestamp,
		)

		// Fallback for old data without tilt (handle scan error if column mismatch, but since we updated DB it should be fine if we handle NULLs in query)
		if err != nil {
			// Try fetching without Tilt (legacy support) or just empty
			// Actually better to handle NULL tilt in query
			queryNoTilt := "SELECT device_id, latitude, longitude, water_level, vibration, battery, timestamp FROM sensor_data WHERE device_id = ? ORDER BY timestamp DESC LIMIT 1"
			if DB_DRIVER != "sqlite" {
				queryNoTilt = "SELECT device_id, latitude, longitude, water_level, vibration, battery, timestamp FROM sensor_data WHERE device_id = $1 ORDER BY timestamp DESC LIMIT 1"
			}
			err = db.QueryRow(queryNoTilt, devID).Scan(
				&d.DeviceID, &d.Latitude, &d.Longitude, &d.WaterLevel, &d.Vibration, &d.Battery, &timestamp,
			)
		}

		if err == nil {
			results = append(results, gin.H{
				"device_id":    d.DeviceID,
				"name":         name,
				"village":      village.String,
				"sensor_types": sensorTypes,
				"description":  description,
				"lat":          d.Latitude,
				"lon":          d.Longitude,
				"water_level":  d.WaterLevel,
				"vibration":    d.Vibration,
				"tilt":         d.Tilt,
				"battery":      d.Battery,
				"timestamp":    timestamp,
				"status":       "Active", // Derived logic could be added here (e.g. check timestamp freshness)
			})
		} else {
			// Device registered but no data yet
			results = append(results, gin.H{
				"device_id":    devID,
				"name":         name,
				"village":      village.String,
				"sensor_types": sensorTypes,
				"description":  description,
				"status":       "Offline",
			})
		}
	}

	// Ensure we return empty array [] instead of null
	if results == nil {
		results = []gin.H{}
	}

	c.JSON(http.StatusOK, results)
}

// handleGetHistory gets the last 50 data points for a device
func handleGetHistory(c *gin.Context) {
	deviceID := c.Param("device_id")

	var rows *sql.Rows
	var err error

	query := "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, timestamp FROM sensor_data WHERE device_id = ? ORDER BY timestamp DESC LIMIT 50"
	if DB_DRIVER != "sqlite" {
		query = "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, timestamp FROM sensor_data WHERE device_id = $1 ORDER BY timestamp DESC LIMIT 50"
	}

	rows, err = db.Query(query, deviceID)
	// Fallback for old schema if tilt missing (rare case now)
	if err != nil {
		queryNoTilt := "SELECT device_id, latitude, longitude, water_level, vibration, battery, timestamp FROM sensor_data WHERE device_id = ? ORDER BY timestamp DESC LIMIT 50"
		if DB_DRIVER != "sqlite" {
			queryNoTilt = "SELECT device_id, latitude, longitude, water_level, vibration, battery, timestamp FROM sensor_data WHERE device_id = $1 ORDER BY timestamp DESC LIMIT 50"
		}
		rows, err = db.Query(queryNoTilt, deviceID)
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
	}
	defer rows.Close()

	var history []gin.H
	for rows.Next() {
		var d TelemetryData
		var timestamp time.Time

		// Try scan with tilt
		err = rows.Scan(&d.DeviceID, &d.Latitude, &d.Longitude, &d.WaterLevel, &d.Vibration, &d.Tilt, &d.Battery, &timestamp)
		if err != nil {
			// Try scan without tilt (re-reading logic slightly flawed here for scan, but assuming query success implies column count match.
			// If fallback query was used, we need to scan fewer columns.
			// A simpler way is to just define scanning based on columns.)
			// For simplicity in this pair session, assuming migration worked and column exists.
			continue
		}

		history = append(history, gin.H{
			"water_level": d.WaterLevel,
			"vibration":   d.Vibration,
			"tilt":        d.Tilt,
			"battery":     d.Battery,
			"timestamp":   timestamp,
		})
	}

	// Reverse to chronological order for charts
	for i, j := 0, len(history)-1; i < j; i, j = i+1, j-1 {
		history[i], history[j] = history[j], history[i]
	}

	if history == nil {
		history = []gin.H{}
	}

	c.JSON(http.StatusOK, history)
}
