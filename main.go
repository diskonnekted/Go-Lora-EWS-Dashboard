package main

import (
	"database/sql"
	"embed"
	"encoding/json"
	"fmt"
	"image"
	"image/color"
	"image/draw"
	"image/jpeg"
	"io/ioutil"
	"bytes"
	"log"
	"net/http"
	"os"
	"time"

	"github.com/gin-contrib/gzip"
	"github.com/gin-gonic/gin"
	_ "github.com/lib/pq"
	_ "modernc.org/sqlite"
	
	"golang.org/x/image/font"
	"golang.org/x/image/font/basicfont"
	"golang.org/x/image/math/fixed"
)

//go:embed *.html
var content embed.FS

// serveEmbedded reads file from embedded FS
func serveEmbedded(c *gin.Context, filename string) {
	data, err := content.ReadFile(filename)
	if err != nil {
		c.String(http.StatusNotFound, "File not found: "+filename)
		return
	}
	c.Data(http.StatusOK, "text/html", data)
}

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
	DB_DRIVER   = getEnv("DB_DRIVER", "sqlite") // "postgres" or "sqlite"
	DB_FILE     = getEnv("DB_FILE", "ews.db")     // Only for SQLite
	API_KEY     = getEnv("API_KEY", "YOUR_SECURE_KEY")
)

// TelemetryData represents the JSON payload from the sensor
type TelemetryData struct {
	DeviceID     string  `json:"device_id" binding:"required"`
	Latitude     float64 `json:"lat"`
	Longitude    float64 `json:"lon"`
	WaterLevel   float64 `json:"water_level"`
	Vibration    float64 `json:"vibration"`
	Tilt         float64 `json:"tilt"`
	Battery      float64 `json:"battery"`
	SoilMoisture float64 `json:"soil_moisture"`
	Temperature  float64 `json:"temperature"`
	Infrared     float64 `json:"infrared"`
	RelayState   float64 `json:"relay_state"`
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
	CameraURL   string  `json:"camera_url"` // New field for ESP32-CAM
	Latitude    float64 `json:"lat" binding:"required"`
	Longitude   float64 `json:"lon" binding:"required"`
	SensorTypes string  `json:"sensor_types"`
	RelayConfig string  `json:"relay_config"` // JSON: {"trigger":"soil_moisture", "threshold":30, "condition":"<"}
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

	// Initialize Schema
	if DB_DRIVER == "sqlite" {
		createTables()
	} else {
		migratePostgres()
	}
}

func migratePostgres() {
	// Simple migration to add columns if they don't exist
	// We ignore errors since checking "IF NOT EXISTS" is version dependent or complex in SQL
	db.Exec("ALTER TABLE devices ADD COLUMN village TEXT")
	db.Exec("ALTER TABLE devices ADD COLUMN camera_url TEXT")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN tilt REAL")
	log.Println("Postgres migration checked.")
}

func createTables() {
	query := `
	CREATE TABLE IF NOT EXISTS devices (
		id INTEGER PRIMARY KEY AUTOINCREMENT,
		device_id TEXT UNIQUE NOT NULL,
		name TEXT NOT NULL,
		village TEXT,
		camera_url TEXT,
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

	// Migration: Add columns if not exist
	// In SQLite, adding duplicate column throws error. We must check first or ignore error safely.
	// Since we are using modernc.org/sqlite, we can just execute and print warning instead of Fatal.
	migrateColumn := func(table, col, def string) {
		// Robust check for SQLite using PRAGMA
		if DB_DRIVER == "sqlite" {
			var count int
			checkQuery := fmt.Sprintf("SELECT count(*) FROM pragma_table_info('%s') WHERE name='%s'", table, col)
			err := db.QueryRow(checkQuery).Scan(&count)
			if err == nil && count > 0 {
				return // Column exists, skip
			}
		}
		
		_, err := db.Exec(fmt.Sprintf("ALTER TABLE %s ADD COLUMN %s %s", table, col, def))
		if err != nil {
			log.Printf("Migration info (safe to ignore if column exists): %v", err)
		}
	}

	migrateColumn("devices", "village", "TEXT")
	migrateColumn("devices", "camera_url", "TEXT")
	migrateColumn("devices", "relay_config", "TEXT")
	migrateColumn("sensor_data", "tilt", "REAL")
	migrateColumn("sensor_data", "soil_moisture", "REAL")
	migrateColumn("sensor_data", "temperature", "REAL")
	migrateColumn("sensor_data", "infrared", "REAL")
	migrateColumn("sensor_data", "relay_state", "REAL")

	log.Println("Database tables initialized.")
}

// Handler to proxy request to Python LoS Service
func handleCalculateLoS(c *gin.Context) {
	// 1. Read JSON from Frontend
	var requestBody map[string]interface{}
	if err := c.ShouldBindJSON(&requestBody); err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": "Invalid JSON"})
		return
	}

	// 2. Prepare Request to Python Service
	pythonServiceURL := "http://localhost:5000/calculate-los"
	jsonData, _ := json.Marshal(requestBody)

	resp, err := http.Post(pythonServiceURL, "application/json", bytes.NewBuffer(jsonData))
	if err != nil {
		c.JSON(http.StatusServiceUnavailable, gin.H{"error": "Python LoS Service unavailable"})
		return
	}
	defer resp.Body.Close()

	// 3. Forward Response back to Frontend
	body, _ := ioutil.ReadAll(resp.Body)
	c.Data(resp.StatusCode, "application/json", body)
}

// handleCameraUpload saves the uploaded image
func handleCameraUpload(c *gin.Context) {
	deviceID := c.Param("device_id")
	
	// Ensure directory exists
	err := os.MkdirAll("data/camera", 0755)
	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "Failed to create directory"})
		return
	}

	// Get the file from form
	file, err := c.FormFile("image")
	if err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": "No image file provided"})
		return
	}

	// Open the uploaded file
	srcFile, err := file.Open()
	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "Failed to open image"})
		return
	}
	defer srcFile.Close()

	// Decode JPEG
	img, err := jpeg.Decode(srcFile)
	if err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": "Invalid JPEG format"})
		return
	}

	// Create a mutable image (RGBA) to draw on
	bounds := img.Bounds()
	rgba := image.NewRGBA(bounds)
	draw.Draw(rgba, bounds, img, image.Point{}, draw.Src)

	// Add Timestamp Text
	addTimestamp(rgba)

	// Save the file
	filename := fmt.Sprintf("data/camera/%s.jpg", deviceID)
	outFile, err := os.Create(filename)
	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "Failed to save image"})
		return
	}
	defer outFile.Close()

	// Encode as JPEG with high quality
	err = jpeg.Encode(outFile, rgba, &jpeg.Options{Quality: 90})
	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{"error": "Failed to encode image"})
		return
	}

	c.JSON(http.StatusOK, gin.H{"message": "Image uploaded and timestamped successfully"})
}

func addTimestamp(img *image.RGBA) {
	// Get current time string
	timeStr := time.Now().Format("2006-01-02 15:04:05")
	
	// Text Color: Yellow
	col := color.RGBA{255, 255, 0, 255} 
	
	// Position: Bottom Left (20, Height-20)
	point := fixed.Point26_6{
		X: fixed.I(20),
		Y: fixed.I(img.Bounds().Dy() - 20),
	}

	d := &font.Drawer{
		Dst:  img,
		Src:  image.NewUniform(col),
		Face: basicfont.Face7x13,
		Dot:  point,
	}
	
	d.DrawString(timeStr)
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
		api.POST("/camera/:device_id", handleCameraUpload)
	}

	// Serve Static HTML Dashboard (Embedded)
	r.GET("/", func(c *gin.Context) { serveEmbedded(c, "index.html") })
	r.GET("/index.html", func(c *gin.Context) { serveEmbedded(c, "index.html") })
	r.GET("/monitor", func(c *gin.Context) { serveEmbedded(c, "monitor.html") })
	r.GET("/monitor.html", func(c *gin.Context) { serveEmbedded(c, "monitor.html") })
	r.GET("/about", func(c *gin.Context) { serveEmbedded(c, "about.html") })
	r.GET("/about.html", func(c *gin.Context) { serveEmbedded(c, "about.html") })
	r.GET("/test_los", func(c *gin.Context) { serveEmbedded(c, "test_los.html") })
	r.GET("/test_los.html", func(c *gin.Context) { serveEmbedded(c, "test_los.html") })
	r.GET("/server_check.html", func(c *gin.Context) { serveEmbedded(c, "server_check.html") })
	
	r.Static("/data", "data")                     // Serve data folder (GeoJSON)
	r.Static("/download", "download")             // Serve download folder (Firmware)

	// Start server
	port := os.Getenv("PORT")
	if port == "" {
		port = "3012"
	}
	
	// Admin Credentials (Basic Auth)
	// You should change these or use environment variables in production
	adminUser := getEnv("ADMIN_USER", "admin")
	adminPass := getEnv("ADMIN_PASS", "admin123")

	// Protected Admin Group
	adminGroup := r.Group("/")
	adminGroup.Use(gin.BasicAuth(gin.Accounts{
		adminUser: adminPass,
	}))
	{
		// Protect the Admin UI
		adminGroup.GET("/admin", func(c *gin.Context) { serveEmbedded(c, "admin.html") })

		// Protect the Device Management APIs (Write operations)
		adminGroup.POST("/api/v1/devices", handleAddDevice)
		adminGroup.PUT("/api/v1/devices/:id", handleUpdateDevice)
		adminGroup.DELETE("/api/v1/devices/:id", handleDeleteDevice)
	}

	// Public Read-Only APIs
	r.GET("/api/v1/latest", handleLatestData)
	r.GET("/api/v1/devices", handleGetDevices) // Public can see list, but not modify
	r.GET("/api/v1/history/:device_id", handleGetHistory)

	// API for Line of Sight (Proxy to Python Service)
	r.POST("/api/v1/calculate-los", handleCalculateLoS)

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
			_, err = db.Exec("INSERT INTO sensor_data (device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, relay_state, timestamp) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
				d.DeviceID, d.Latitude, d.Longitude, d.WaterLevel, d.Vibration, d.Tilt, d.Battery, d.SoilMoisture, d.Temperature, d.Infrared, d.RelayState, time.Now())
		} else {
			query := `
				INSERT INTO sensor_data (device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, relay_state, timestamp)
				VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12)
			`
			_, err = db.Exec(query, d.DeviceID, d.Latitude, d.Longitude, d.WaterLevel, d.Vibration, d.Tilt, d.Battery, d.SoilMoisture, d.Temperature, d.Infrared, d.RelayState, time.Now())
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
	rows, err := db.Query("SELECT id, device_id, name, village, camera_url, latitude, longitude, sensor_types, relay_config, description FROM devices ORDER BY id ASC")
	if err != nil {
		// Fallback for backward compatibility
		rows, err = db.Query("SELECT id, device_id, name, village, '' as camera_url, latitude, longitude, sensor_types, '' as relay_config, description FROM devices ORDER BY id ASC")
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
	}
	defer rows.Close()

	var devices []Device
	for rows.Next() {
		var d Device
		var village, cameraURL, relayConfig sql.NullString // Handle nulls
		if err := rows.Scan(&d.ID, &d.DeviceID, &d.Name, &village, &cameraURL, &d.Latitude, &d.Longitude, &d.SensorTypes, &relayConfig, &d.Description); err != nil {
			continue
		}
		if village.Valid {
			d.Village = village.String
		}
		if cameraURL.Valid {
			d.CameraURL = cameraURL.String
		}
		if relayConfig.Valid {
			d.RelayConfig = relayConfig.String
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

	query := `INSERT INTO devices (device_id, name, village, camera_url, latitude, longitude, sensor_types, relay_config, description) VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9) RETURNING id`

	// SQLite specific adjustment
	if DB_DRIVER == "sqlite" {
		res, err := db.Exec("INSERT INTO devices (device_id, name, village, camera_url, latitude, longitude, sensor_types, relay_config, description) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
			d.DeviceID, d.Name, d.Village, d.CameraURL, d.Latitude, d.Longitude, d.SensorTypes, d.RelayConfig, d.Description)
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
		id, _ := res.LastInsertId()
		d.ID = int(id)
	} else {
		// Postgres
		err := db.QueryRow(query, d.DeviceID, d.Name, d.Village, d.CameraURL, d.Latitude, d.Longitude, d.SensorTypes, d.RelayConfig, d.Description).Scan(&d.ID)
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

// handleUpdateDevice updates an existing device
func handleUpdateDevice(c *gin.Context) {
	id := c.Param("id")
	var d Device
	if err := c.ShouldBindJSON(&d); err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": err.Error()})
		return
	}

	var err error
	if DB_DRIVER == "sqlite" {
		_, err = db.Exec("UPDATE devices SET name=?, village=?, camera_url=?, latitude=?, longitude=?, sensor_types=?, relay_config=?, description=? WHERE id=?",
			d.Name, d.Village, d.CameraURL, d.Latitude, d.Longitude, d.SensorTypes, d.RelayConfig, d.Description, id)
	} else {
		_, err = db.Exec("UPDATE devices SET name=$1, village=$2, camera_url=$3, latitude=$4, longitude=$5, sensor_types=$6, relay_config=$7, description=$8 WHERE id=$9",
			d.Name, d.Village, d.CameraURL, d.Latitude, d.Longitude, d.SensorTypes, d.RelayConfig, d.Description, id)
	}

	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
		return
	}
	c.JSON(http.StatusOK, gin.H{"message": "Device updated"})
}

// handleLatestData gets the latest telemetry for all devices
func handleLatestData(c *gin.Context) {
	// Logic: Get list of all devices with details, then find latest data for each
	rows, err := db.Query("SELECT device_id, name, village, camera_url, sensor_types, description, latitude, longitude FROM devices")
	if err != nil {
		// Fallback
		rows, err = db.Query("SELECT device_id, name, '' as village, '' as camera_url, sensor_types, description, latitude, longitude FROM devices")
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
	}
	defer rows.Close()

	var results []gin.H

	for rows.Next() {
		var devID, name, sensorTypes, description string
		var village, cameraURL sql.NullString
		var devLat, devLon float64
		rows.Scan(&devID, &name, &village, &cameraURL, &sensorTypes, &description, &devLat, &devLon)

		var d TelemetryData
		var timestamp time.Time
		var err error

		// Prepare query for latest data including Soil Moisture
		query := "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, timestamp FROM sensor_data WHERE device_id = ? ORDER BY timestamp DESC LIMIT 1"
		
		// Execute query
		err = db.QueryRow(query, devID).Scan(
			&d.DeviceID, &d.Latitude, &d.Longitude, &d.WaterLevel, &d.Vibration, &d.Tilt, &d.Battery, &d.SoilMoisture, &d.Temperature, &d.Infrared, &timestamp,
		)

		if err == nil {
			
			results = append(results, gin.H{
				"device_id":     d.DeviceID,
				"name":          name,
				"village":       village.String,
				"camera_url":    cameraURL.String,
				"sensor_types":  sensorTypes,
				"description":   description,
				"lat":           d.Latitude,
				"lon":           d.Longitude,
				"water_level":   d.WaterLevel,
				"vibration":     d.Vibration,
				"tilt":          d.Tilt,
				"battery":       d.Battery,
				"soil_moisture": d.SoilMoisture,
				"temperature":   d.Temperature,
				"infrared":      d.Infrared,
				"timestamp":     timestamp,
				"status":        "Active", 
			})
		} else {
			// Fallback: Maybe column doesn't exist yet or no data?
			// Just return Offline status if query failed or no rows
			// To be robust, we could check specific error, but for now assume no data.
			results = append(results, gin.H{
				"device_id":    devID,
				"name":         name,
				"village":      village.String,
				"camera_url":   cameraURL.String,
				"sensor_types": sensorTypes,
				"description":  description,
				"lat":          devLat,
				"lon":          devLon,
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

	query := "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, timestamp FROM sensor_data WHERE device_id = ? ORDER BY timestamp DESC LIMIT 50"
	if DB_DRIVER != "sqlite" {
		query = "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, timestamp FROM sensor_data WHERE device_id = $1 ORDER BY timestamp DESC LIMIT 50"
	}

	rows, err = db.Query(query, deviceID)
	// Fallback logic removed as we assume schema is updated
	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
		return
	}
	defer rows.Close()

	var history []gin.H
	for rows.Next() {
		var d TelemetryData
		var timestamp time.Time

		err = rows.Scan(&d.DeviceID, &d.Latitude, &d.Longitude, &d.WaterLevel, &d.Vibration, &d.Tilt, &d.Battery, &d.SoilMoisture, &d.Temperature, &d.Infrared, &timestamp)
		if err != nil {
			continue
		}
		
		history = append(history, gin.H{
			"water_level":   d.WaterLevel,
			"vibration":     d.Vibration,
			"tilt":          d.Tilt,
			"battery":       d.Battery,
			"soil_moisture": d.SoilMoisture,
			"temperature":   d.Temperature,
			"infrared":      d.Infrared,
			"timestamp":     timestamp,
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
