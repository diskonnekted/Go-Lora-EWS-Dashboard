package main

import (
	"bytes"
	"context"
	"database/sql"
	"embed"
	"encoding/csv"
	"encoding/json"
	"fmt"
	"image"
	"image/color"
	"image/draw"
	"image/jpeg"
	"image/png"
	"io"
	"io/ioutil"
	"log"
	"net"
	"net/http"
	"net/url"
	"os"
	"strconv"
	"strings"
	"sync"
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
	DB_FILE     = getEnv("DB_FILE", "ews.db")   // Only for SQLite
	API_KEY     = getEnv("API_KEY", "YOUR_SECURE_KEY")
)

var upstreamForceIPv4 = strings.TrimSpace(getEnv("FORCE_IPV4", "")) == "1"

var upstreamTransport = func() *http.Transport {
	dialer := &net.Dialer{
		Timeout:   12 * time.Second,
		KeepAlive: 30 * time.Second,
	}
	dialContext := dialer.DialContext
	if upstreamForceIPv4 {
		dialContext = func(ctx context.Context, network, addr string) (net.Conn, error) {
			return dialer.DialContext(ctx, "tcp4", addr)
		}
	}
	return &http.Transport{
		Proxy:               http.ProxyFromEnvironment,
		DialContext:         dialContext,
		ForceAttemptHTTP2:   false,
		TLSHandshakeTimeout: 10 * time.Second,
	}
}()

func upstreamClient(timeout time.Duration) *http.Client {
	return &http.Client{Timeout: timeout, Transport: upstreamTransport}
}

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
	DistanceCM   float64 `json:"distance_cm"`

	GPSLat      float64 `json:"gps_lat"`
	GPSLon      float64 `json:"gps_lon"`
	GPSSats     float64 `json:"gps_sats"`
	GPSHdop     float64 `json:"gps_hdop"`
	GPSAltM     float64 `json:"gps_alt_m"`
	GPSSpeedKmh float64 `json:"gps_speed_kmh"`
	GPSCourse   float64 `json:"gps_course_deg"`
	GPSShiftM   float64 `json:"gps_shift_m"`

	BMPTempC      float64 `json:"bmp_temp_c"`
	BMPPressureHP float64 `json:"bmp_pressure_hpa"`
	BMPAltitudeM  float64 `json:"bmp_alt_m"`
	BMEHumidityRH float64 `json:"bme_humidity_rh"`

	LightLux float64 `json:"light_lux"`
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
	Village     string  `json:"village"`    // New field
	CameraURL   string  `json:"camera_url"` // New field for ESP32-CAM
	Latitude    float64 `json:"lat" binding:"required"`
	Longitude   float64 `json:"lon" binding:"required"`
	SensorTypes string  `json:"sensor_types"`
	RelayConfig string  `json:"relay_config"` // JSON: {"trigger":"soil_moisture", "threshold":30, "condition":"<"}
	Description string  `json:"description"`
}

var db *sql.DB
var telemetryQueue chan TelemetryData

func sqliteDSN(dbFile string) string {
	base := strings.TrimSpace(dbFile)
	if base == "" {
		base = "ews.db"
	}
	if !strings.HasPrefix(base, "file:") {
		base = "file:" + base
	}
	sep := "?"
	if strings.Contains(base, "?") {
		sep = "&"
	}
	return base + sep + "_pragma=journal_mode(WAL)&_pragma=synchronous(NORMAL)&_pragma=busy_timeout(5000)&_pragma=temp_store(MEMORY)"
}

func isSQLiteBusy(err error) bool {
	if err == nil {
		return false
	}
	msg := err.Error()
	return strings.Contains(msg, "SQLITE_BUSY") || strings.Contains(msg, "database is locked")
}

func withSQLiteRetry(attempts int, fn func() error) error {
	if DB_DRIVER != "sqlite" {
		return fn()
	}
	if attempts < 1 {
		attempts = 1
	}
	var err error
	for i := 0; i < attempts; i++ {
		err = fn()
		if err == nil {
			return nil
		}
		if !isSQLiteBusy(err) {
			return err
		}
		time.Sleep(time.Duration(50*(i+1)) * time.Millisecond)
	}
	return err
}

func initSQLitePragmas() {
	_, _ = db.Exec("PRAGMA journal_mode=WAL;")
	_, _ = db.Exec("PRAGMA synchronous=NORMAL;")
	_, _ = db.Exec("PRAGMA busy_timeout=5000;")
	_, _ = db.Exec("PRAGMA temp_store=MEMORY;")
}

func initDB() {
	var err error
	var connStr string

	if DB_DRIVER == "sqlite" {
		connStr = sqliteDSN(DB_FILE)
		log.Printf("Using SQLite database: %s", connStr)
		db, err = sql.Open("sqlite", connStr)
		db.SetMaxOpenConns(8)
		db.SetMaxIdleConns(8)
		db.SetConnMaxLifetime(0)
		initSQLitePragmas()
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

func saveTelemetryToDB(d TelemetryData) error {
	return withSQLiteRetry(8, func() error {
		var dbLat, dbLon float64
		var err error

		if DB_DRIVER == "sqlite" {
			err = db.QueryRow("SELECT latitude, longitude FROM devices WHERE device_id = ?", d.DeviceID).Scan(&dbLat, &dbLon)
		} else {
			err = db.QueryRow("SELECT latitude, longitude FROM devices WHERE device_id = $1", d.DeviceID).Scan(&dbLat, &dbLon)
		}
		if err == nil {
			d.Latitude = dbLat
			d.Longitude = dbLon
		}

		if DB_DRIVER == "sqlite" {
			_, err = db.Exec(
				"INSERT INTO sensor_data (device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, relay_state, distance_cm, gps_lat, gps_lon, gps_sats, gps_hdop, gps_alt_m, gps_speed_kmh, gps_course_deg, gps_shift_m, bmp_temp_c, bmp_pressure_hpa, bmp_alt_m, bme_humidity_rh, light_lux, timestamp) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
				d.DeviceID,
				d.Latitude, d.Longitude,
				d.WaterLevel, d.Vibration, d.Tilt, d.Battery,
				d.SoilMoisture, d.Temperature, d.Infrared, d.RelayState,
				d.DistanceCM,
				d.GPSLat, d.GPSLon, d.GPSSats, d.GPSHdop, d.GPSAltM, d.GPSSpeedKmh, d.GPSCourse, d.GPSShiftM,
				d.BMPTempC, d.BMPPressureHP, d.BMPAltitudeM,
				d.BMEHumidityRH,
				d.LightLux,
				time.Now(),
			)
			return err
		}

		query := `
			INSERT INTO sensor_data (
				device_id, latitude, longitude,
				water_level, vibration, tilt, battery,
				soil_moisture, temperature, infrared, relay_state,
				distance_cm,
				gps_lat, gps_lon, gps_sats, gps_hdop, gps_alt_m, gps_speed_kmh, gps_course_deg, gps_shift_m,
				bmp_temp_c, bmp_pressure_hpa, bmp_alt_m, bme_humidity_rh,
				light_lux,
				timestamp
			)
			VALUES (
				$1, $2, $3,
				$4, $5, $6, $7,
				$8, $9, $10, $11,
				$12,
				$13, $14, $15, $16, $17, $18, $19, $20,
				$21, $22, $23, $24,
				$25,
				$26
			)
		`
		_, err = db.Exec(
			query,
			d.DeviceID,
			d.Latitude, d.Longitude,
			d.WaterLevel, d.Vibration, d.Tilt, d.Battery,
			d.SoilMoisture, d.Temperature, d.Infrared, d.RelayState,
			d.DistanceCM,
			d.GPSLat, d.GPSLon, d.GPSSats, d.GPSHdop, d.GPSAltM, d.GPSSpeedKmh, d.GPSCourse, d.GPSShiftM,
			d.BMPTempC, d.BMPPressureHP, d.BMPAltitudeM,
			d.BMEHumidityRH,
			d.LightLux,
			time.Now(),
		)
		return err
	})
}

func startTelemetryWriter() {
	if telemetryQueue != nil {
		return
	}
	telemetryQueue = make(chan TelemetryData, 5000)
	go func() {
		for d := range telemetryQueue {
			if err := saveTelemetryToDB(d); err != nil {
				log.Printf("Error saving telemetry: %v", err)
			}
		}
	}()
}

func migratePostgres() {
	// Simple migration to add columns if they don't exist
	// We ignore errors since checking "IF NOT EXISTS" is version dependent or complex in SQL
	db.Exec("ALTER TABLE devices ADD COLUMN village TEXT")
	db.Exec("ALTER TABLE devices ADD COLUMN camera_url TEXT")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN tilt REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN soil_moisture REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN temperature REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN infrared REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN relay_state REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN distance_cm REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN gps_lat REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN gps_lon REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN gps_sats REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN gps_hdop REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN gps_alt_m REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN gps_speed_kmh REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN gps_course_deg REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN gps_shift_m REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN bmp_temp_c REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN bmp_pressure_hpa REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN bmp_alt_m REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN bme_humidity_rh REAL")
	db.Exec("ALTER TABLE sensor_data ADD COLUMN light_lux REAL")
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
	migrateColumn("sensor_data", "distance_cm", "REAL")
	migrateColumn("sensor_data", "gps_lat", "REAL")
	migrateColumn("sensor_data", "gps_lon", "REAL")
	migrateColumn("sensor_data", "gps_sats", "REAL")
	migrateColumn("sensor_data", "gps_hdop", "REAL")
	migrateColumn("sensor_data", "gps_alt_m", "REAL")
	migrateColumn("sensor_data", "gps_speed_kmh", "REAL")
	migrateColumn("sensor_data", "gps_course_deg", "REAL")
	migrateColumn("sensor_data", "gps_shift_m", "REAL")
	migrateColumn("sensor_data", "bmp_temp_c", "REAL")
	migrateColumn("sensor_data", "bmp_pressure_hpa", "REAL")
	migrateColumn("sensor_data", "bmp_alt_m", "REAL")
	migrateColumn("sensor_data", "bme_humidity_rh", "REAL")
	migrateColumn("sensor_data", "light_lux", "REAL")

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
	pythonServiceURL := "http://localhost:5055/calculate-los"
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
	startTelemetryWriter()

	// Initialize Gin
	r := gin.Default()

	// Enable Gzip compression
	r.Use(gzip.Gzip(gzip.DefaultCompression, gzip.WithExcludedPaths([]string{"/cctv/test.mjpeg"})))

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

	r.Static("/data", "data")         // Serve data folder (GeoJSON)
	r.Static("/download", "download") // Serve download folder (Firmware)
	r.Static("/manual", "manual")     // Serve manual HTML/MD (docs)
	r.GET("/gibs/wms", handleGIBSWMSProxy)
	r.GET("/api/v1/gibs/wms", handleGIBSWMSProxy)
	r.GET("/inarisk/image", handleInaRiskImageProxy)
	r.GET("/api/v1/inarisk/image", handleInaRiskImageProxy)
	r.GET("/inarisk/legend", handleInaRiskLegendProxy)
	r.GET("/api/v1/inarisk/legend", handleInaRiskLegendProxy)
	r.GET("/sipasti/api", handleSipastiAPIProxy)
	r.GET("/api/v1/sipasti/api", handleSipastiAPIProxy)
	r.GET("/api/v1/epic/latest", handleEPICLatest)
	r.GET("/api/v1/epic/thumb", handleEPICThumb)
	r.GET("/cctv/test.mjpeg", handleCCTVTestMJPEG)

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
		adminGroup.GET("/logs", func(c *gin.Context) { serveEmbedded(c, "logs.html") })
		adminGroup.GET("/logs.html", func(c *gin.Context) { serveEmbedded(c, "logs.html") })
		adminGroup.GET("/logs/html", func(c *gin.Context) { c.Redirect(http.StatusMovedPermanently, "/logs") })

		// Protect the Device Management APIs (Write operations)
		adminGroup.POST("/api/v1/devices", handleAddDevice)
		adminGroup.PUT("/api/v1/devices/:id", handleUpdateDevice)
		adminGroup.DELETE("/api/v1/devices/:id", handleDeleteDevice)

		adminGroup.GET("/api/v1/logs", handleLogsJSON)
		adminGroup.GET("/api/v1/logs.csv", handleLogsCSV)
	}

	// Public Read-Only APIs
	r.GET("/api/v1/latest", handleLatestData)
	r.GET("/api/v1/devices", handleGetDevices) // Public can see list, but not modify
	r.GET("/api/v1/history/:device_id", handleGetHistory)
	r.GET("/api/v1/hydro", handleHydro)

	// API for Line of Sight (Proxy to Python Service)
	r.POST("/api/v1/calculate-los", handleCalculateLoS)

	if err := r.Run(":" + port); err != nil {
		log.Fatalf("Failed to run server: %v", err)
	}
}

func handleGIBSWMSProxy(c *gin.Context) {
	allowed := map[string]struct{}{
		"service":       {},
		"request":       {},
		"layers":        {},
		"layer":         {},
		"styles":        {},
		"format":        {},
		"transparent":   {},
		"version":       {},
		"time":          {},
		"width":         {},
		"height":        {},
		"srs":           {},
		"crs":           {},
		"bbox":          {},
		"exceptions":    {},
		"bgcolor":       {},
		"feature_count": {},
	}

	q := url.Values{}
	for key, vals := range c.Request.URL.Query() {
		k := strings.ToLower(key)
		if _, ok := allowed[k]; !ok {
			continue
		}
		for _, v := range vals {
			if len(v) > 4096 {
				continue
			}
			q.Add(k, v)
		}
	}

	if strings.ToLower(q.Get("service")) == "" {
		q.Set("service", "WMS")
	}
	if strings.ToLower(q.Get("request")) == "" {
		q.Set("request", "GetMap")
	}
	if q.Get("version") == "" {
		q.Set("version", "1.1.1")
	}

	upstream := url.URL{
		Scheme:   "https",
		Host:     "gibs.earthdata.nasa.gov",
		Path:     "/wms/epsg3857/best/wms.cgi",
		RawQuery: q.Encode(),
	}

	req, err := http.NewRequestWithContext(c.Request.Context(), http.MethodGet, upstream.String(), nil)
	if err != nil {
		c.String(http.StatusBadGateway, "bad upstream request")
		return
	}
	req.Header.Set("User-Agent", "Mozilla/5.0")

	client := upstreamClient(20 * time.Second)
	resp, err := client.Do(req)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream fetch failed", "detail": err.Error(), "upstream": upstream.Host})
		return
	}
	defer resp.Body.Close()

	ct := resp.Header.Get("Content-Type")
	if ct != "" {
		c.Writer.Header().Set("Content-Type", ct)
	}
	if strings.HasPrefix(ct, "image/") {
		c.Writer.Header().Set("Cache-Control", "public, max-age=3600")
	}

	c.Status(resp.StatusCode)
	_, _ = io.Copy(c.Writer, resp.Body)
}

type inariskCacheEntry struct {
	expiresAt   time.Time
	payload     []byte
	contentType string
}

var inariskCacheMu sync.RWMutex
var inariskCache = map[string]inariskCacheEntry{}
var inariskLegendCacheMu sync.RWMutex
var inariskLegendCache = map[string]inariskCacheEntry{}

func inariskColorForValue01(v float64) color.RGBA {
	if v < 0 {
		v = 0
	}
	if v > 1 {
		v = 1
	}

	low := color.RGBA{R: 34, G: 197, B: 94, A: 255}
	mid := color.RGBA{R: 250, G: 204, B: 21, A: 255}
	high := color.RGBA{R: 239, G: 68, B: 68, A: 255}

	lerp := func(a, b uint8, t float64) uint8 {
		if t < 0 {
			t = 0
		}
		if t > 1 {
			t = 1
		}
		return uint8(float64(a) + (float64(b)-float64(a))*t + 0.5)
	}

	if v <= 0.5 {
		t := v / 0.5
		return color.RGBA{
			R: lerp(low.R, mid.R, t),
			G: lerp(low.G, mid.G, t),
			B: lerp(low.B, mid.B, t),
			A: 255,
		}
	}

	t := (v - 0.5) / 0.5
	return color.RGBA{
		R: lerp(mid.R, high.R, t),
		G: lerp(mid.G, high.G, t),
		B: lerp(mid.B, high.B, t),
		A: 255,
	}
}

func inariskColorizePNG(input []byte) ([]byte, error) {
	img, _, err := image.Decode(bytes.NewReader(input))
	if err != nil {
		return nil, err
	}

	b := img.Bounds()
	out := image.NewRGBA(b)
	draw.Draw(out, b, img, b.Min, draw.Src)

	for y := b.Min.Y; y < b.Max.Y; y++ {
		for x := b.Min.X; x < b.Max.X; x++ {
			r, g, bb, a := out.At(x, y).RGBA()
			if a == 0 {
				continue
			}
			v := (0.2126*float64(r) + 0.7152*float64(g) + 0.0722*float64(bb)) / 65535.0
			c := inariskColorForValue01(v)
			c.A = uint8(float64(a)/65535.0*255.0 + 0.5)
			out.SetRGBA(x, y, c)
		}
	}

	var buf bytes.Buffer
	enc := png.Encoder{CompressionLevel: png.BestSpeed}
	if err := enc.Encode(&buf, out); err != nil {
		return nil, err
	}
	return buf.Bytes(), nil
}

func handleInaRiskImageProxy(c *gin.Context) {
	layer := strings.TrimSpace(strings.ToLower(c.Query("layer")))
	upstream := ""
	switch layer {
	case "hazard":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_TANAHLONGSOR/ImageServer/exportImage"
	case "risk":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_RISIKO_TANAH_LONGSOR/ImageServer/exportImage"
	case "hazard_flood":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_BANJIR/ImageServer/exportImage"
	case "hazard_flashflood":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_BANJIRBANDANG/ImageServer/exportImage"
	case "risk_flood":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/layer_risiko_banjir/ImageServer/exportImage"
	case "hazard_earthquake":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_GEMPABUMI/ImageServer/exportImage"
	case "hazard_extreme_weather":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_CUACAEKSTRIM/ImageServer/exportImage"
	case "hazard_drought":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_KEKERINGAN/ImageServer/exportImage"
	case "hazard_wildfire":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_KARHUTLA/ImageServer/exportImage"
	case "hazard_tsunami":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_TSUNAMI/ImageServer/exportImage"
	case "multi_hazard":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_MULTI_BAHAYA/ImageServer/exportImage"
	case "capacity":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_KAPASITAS_2021/ImageServer/exportImage"
	default:
		c.JSON(http.StatusBadRequest, gin.H{"error": "invalid layer"})
		return
	}

	allowed := map[string]struct{}{
		"bbox":                 {},
		"bboxsr":               {},
		"imagesr":              {},
		"size":                 {},
		"format":               {},
		"transparent":          {},
		"f":                    {},
		"compression":          {},
		"noData":               {},
		"noDataInterpretation": {},
	}

	q := url.Values{}
	q.Set("transparent", "true")
	q.Set("format", "png32")
	q.Set("f", "image")

	for key, vals := range c.Request.URL.Query() {
		k := strings.ToLower(key)
		if k == "layer" {
			continue
		}
		if _, ok := allowed[k]; !ok {
			continue
		}
		for _, v := range vals {
			q.Add(key, v)
		}
	}

	u := upstream + "?" + q.Encode()

	now := time.Now()
	inariskCacheMu.RLock()
	if entry, ok := inariskCache[u]; ok && now.Before(entry.expiresAt) {
		inariskCacheMu.RUnlock()
		if entry.contentType != "" {
			c.Writer.Header().Set("Content-Type", entry.contentType)
		} else {
			c.Writer.Header().Set("Content-Type", "image/png")
		}
		c.Writer.Header().Set("Cache-Control", "public, max-age=600")
		c.Status(http.StatusOK)
		_, _ = c.Writer.Write(entry.payload)
		return
	}
	inariskCacheMu.RUnlock()

	req, err := http.NewRequestWithContext(c.Request.Context(), http.MethodGet, u, nil)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream request error"})
		return
	}
	req.Header.Set("User-Agent", "Mozilla/5.0")

	client := upstreamClient(25 * time.Second)
	resp, err := client.Do(req)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream fetch failed", "detail": err.Error(), "upstream": req.URL.Host})
		return
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(resp.Body)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream read failed"})
		return
	}
	if resp.StatusCode != http.StatusOK {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream status", "status": resp.StatusCode})
		return
	}

	ct := resp.Header.Get("Content-Type")
	if ct == "" {
		ct = "image/png"
	}
	outBody := body
	outCT := ct
	if strings.Contains(strings.ToLower(outCT), "image/png") {
		if recolored, err := inariskColorizePNG(body); err == nil && len(recolored) > 0 {
			outBody = recolored
			outCT = "image/png"
		}
	}

	c.Writer.Header().Set("Content-Type", outCT)
	c.Writer.Header().Set("Cache-Control", "public, max-age=600")
	c.Status(http.StatusOK)
	_, _ = c.Writer.Write(outBody)

	inariskCacheMu.Lock()
	if len(inariskCache) > 600 {
		inariskCache = map[string]inariskCacheEntry{}
	}
	inariskCache[u] = inariskCacheEntry{expiresAt: now.Add(10 * time.Minute), payload: outBody, contentType: outCT}
	inariskCacheMu.Unlock()
}

func handleInaRiskLegendProxy(c *gin.Context) {
	layer := strings.TrimSpace(strings.ToLower(c.Query("layer")))
	upstream := ""
	switch layer {
	case "hazard":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_TANAHLONGSOR/ImageServer/legend"
	case "risk":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_RISIKO_TANAH_LONGSOR/ImageServer/legend"
	case "hazard_flood":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_BANJIR/ImageServer/legend"
	case "hazard_flashflood":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_BANJIRBANDANG/ImageServer/legend"
	case "risk_flood":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/layer_risiko_banjir/ImageServer/legend"
	case "hazard_earthquake":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_GEMPABUMI/ImageServer/legend"
	case "hazard_extreme_weather":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_CUACAEKSTRIM/ImageServer/legend"
	case "hazard_drought":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_KEKERINGAN/ImageServer/legend"
	case "hazard_wildfire":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_KARHUTLA/ImageServer/legend"
	case "hazard_tsunami":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_BAHAYA_TSUNAMI/ImageServer/legend"
	case "multi_hazard":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_MULTI_BAHAYA/ImageServer/legend"
	case "capacity":
		upstream = "https://gis.bnpb.go.id/server/rest/services/inarisk/INDEKS_KAPASITAS/ImageServer/legend"
	default:
		c.JSON(http.StatusBadRequest, gin.H{"error": "invalid layer"})
		return
	}

	cacheKey := layer
	now := time.Now()
	inariskLegendCacheMu.RLock()
	if entry, ok := inariskLegendCache[cacheKey]; ok && now.Before(entry.expiresAt) {
		inariskLegendCacheMu.RUnlock()
		ct := entry.contentType
		if ct == "" {
			ct = "application/json; charset=utf-8"
		}
		c.Writer.Header().Set("Cache-Control", "public, max-age=600")
		c.Data(http.StatusOK, ct, entry.payload)
		return
	}
	inariskLegendCacheMu.RUnlock()

	u, _ := url.Parse(upstream)
	q := u.Query()
	q.Set("f", "pjson")
	u.RawQuery = q.Encode()

	req, err := http.NewRequestWithContext(c.Request.Context(), http.MethodGet, u.String(), nil)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "bad upstream request"})
		return
	}
	req.Header.Set("User-Agent", "Mozilla/5.0")

	client := upstreamClient(25 * time.Second)
	resp, err := client.Do(req)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream fetch failed", "detail": err.Error(), "upstream": req.URL.Host})
		return
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(resp.Body)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream read failed"})
		return
	}
	if resp.StatusCode != http.StatusOK {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream status", "status": resp.StatusCode})
		return
	}

	ct := resp.Header.Get("Content-Type")
	if ct == "" {
		ct = "application/json; charset=utf-8"
	}
	c.Writer.Header().Set("Cache-Control", "public, max-age=600")
	c.Data(http.StatusOK, ct, body)

	inariskLegendCacheMu.Lock()
	if len(inariskLegendCache) > 80 {
		inariskLegendCache = map[string]inariskCacheEntry{}
	}
	inariskLegendCache[cacheKey] = inariskCacheEntry{expiresAt: now.Add(10 * time.Minute), payload: body, contentType: ct}
	inariskLegendCacheMu.Unlock()
}

func handleCCTVTestMJPEG(c *gin.Context) {
	w := c.Writer
	flusher, ok := w.(http.Flusher)
	if !ok {
		c.String(http.StatusInternalServerError, "Streaming not supported")
		return
	}

	boundary := "frame"
	w.Header().Set("Content-Type", "multipart/x-mixed-replace; boundary="+boundary)
	w.Header().Set("Cache-Control", "no-store, no-cache, must-revalidate, max-age=0")
	w.Header().Set("Pragma", "no-cache")
	w.Header().Set("Connection", "keep-alive")
	c.Status(http.StatusOK)

	ticker := time.NewTicker(200 * time.Millisecond)
	defer ticker.Stop()

	ctx := c.Request.Context()
	frameW, frameH := 640, 360

	for {
		select {
		case <-ctx.Done():
			return
		case t := <-ticker.C:
			img := image.NewRGBA(image.Rect(0, 0, frameW, frameH))
			draw.Draw(img, img.Bounds(), image.NewUniform(color.RGBA{10, 10, 10, 255}), image.Point{}, draw.Src)

			x := int(t.UnixNano()/1e7) % (frameW + 220)
			bar := image.Rect(x-220, 60, x, frameH-60).Intersect(img.Bounds())
			if bar.Dx() > 0 && bar.Dy() > 0 {
				draw.Draw(img, bar, image.NewUniform(color.RGBA{0, 255, 255, 255}), image.Point{}, draw.Src)
			}

			addTimestamp(img)

			d := &font.Drawer{
				Dst:  img,
				Src:  image.NewUniform(color.RGBA{255, 255, 255, 255}),
				Face: basicfont.Face7x13,
				Dot: fixed.Point26_6{
					X: fixed.I(20),
					Y: fixed.I(40),
				},
			}
			d.DrawString("CCTV TEST STREAM (MJPEG)")

			var buf bytes.Buffer
			if err := jpeg.Encode(&buf, img, &jpeg.Options{Quality: 80}); err != nil {
				return
			}

			_, _ = fmt.Fprintf(w, "--%s\r\nContent-Type: image/jpeg\r\nContent-Length: %d\r\n\r\n", boundary, buf.Len())
			_, _ = w.Write(buf.Bytes())
			_, _ = w.Write([]byte("\r\n"))
			flusher.Flush()
		}
	}
}

type sipastiCacheEntry struct {
	expiresAt   time.Time
	payload     []byte
	contentType string
}

var sipastiCacheMu sync.RWMutex
var sipastiCache = map[string]sipastiCacheEntry{}

func handleSipastiAPIProxy(c *gin.Context) {
	kind := strings.TrimSpace(strings.ToLower(c.Query("kind")))
	upstreamPath := ""
	switch kind {
	case "water_level_all":
		upstreamPath = "/water_level/all/"
	case "gnss_all":
		upstreamPath = "/gnss/all/"
	case "water_quality_all":
		upstreamPath = "/water_quality/all/"
	default:
		c.JSON(http.StatusBadRequest, gin.H{"error": "invalid kind"})
		return
	}

	upstream := url.URL{
		Scheme: "https",
		Host:   "geologi.esdm.go.id",
		Path:   "/sipasti/app/api" + upstreamPath,
	}

	now := time.Now()
	sipastiCacheMu.RLock()
	if entry, ok := sipastiCache[kind]; ok && now.Before(entry.expiresAt) {
		sipastiCacheMu.RUnlock()
		ct := entry.contentType
		if ct == "" {
			ct = "application/json; charset=utf-8"
		}
		c.Writer.Header().Set("Cache-Control", "public, max-age=300")
		c.Data(http.StatusOK, ct, entry.payload)
		return
	}
	sipastiCacheMu.RUnlock()

	req, err := http.NewRequestWithContext(c.Request.Context(), http.MethodGet, upstream.String(), nil)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream request error"})
		return
	}
	req.Header.Set("User-Agent", "Mozilla/5.0")

	client := upstreamClient(25 * time.Second)
	resp, err := client.Do(req)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream fetch failed", "detail": err.Error(), "upstream": upstream.Host})
		return
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(resp.Body)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream read failed"})
		return
	}
	if resp.StatusCode != http.StatusOK {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream status", "status": resp.StatusCode})
		return
	}

	ct := resp.Header.Get("Content-Type")
	if ct == "" {
		ct = "application/json; charset=utf-8"
	}

	c.Writer.Header().Set("Cache-Control", "public, max-age=300")
	c.Data(http.StatusOK, ct, body)

	sipastiCacheMu.Lock()
	if len(sipastiCache) > 50 {
		sipastiCache = map[string]sipastiCacheEntry{}
	}
	sipastiCache[kind] = sipastiCacheEntry{expiresAt: now.Add(5 * time.Minute), payload: body, contentType: ct}
	sipastiCacheMu.Unlock()
}

type hydroCacheEntry struct {
	expiresAt time.Time
	payload   []byte
}

var hydroCacheMu sync.RWMutex
var hydroCache = map[string]hydroCacheEntry{}

type epicMetaItem struct {
	Image string `json:"image"`
	Date  string `json:"date"`
}

type epicCacheEntry struct {
	expiresAt time.Time
	payload   []byte
}

var epicMetaCacheMu sync.RWMutex
var epicMetaCache = map[string]epicCacheEntry{}
var epicThumbCacheMu sync.RWMutex
var epicThumbCache = map[string]inariskCacheEntry{}

func epicProductEndpoint(product string) (string, bool) {
	switch strings.ToLower(strings.TrimSpace(product)) {
	case "natural":
		return "https://epic.gsfc.nasa.gov/api/natural", true
	case "cloud":
		return "https://epic.gsfc.nasa.gov/api/cloud", true
	default:
		return "", false
	}
}

func handleEPICLatest(c *gin.Context) {
	product := strings.ToLower(strings.TrimSpace(c.Query("product")))
	upstream, ok := epicProductEndpoint(product)
	if !ok {
		c.JSON(http.StatusBadRequest, gin.H{"error": "invalid product"})
		return
	}

	now := time.Now()
	epicMetaCacheMu.RLock()
	if entry, ok := epicMetaCache[product]; ok && now.Before(entry.expiresAt) {
		epicMetaCacheMu.RUnlock()
		c.Writer.Header().Set("Cache-Control", "public, max-age=300")
		c.Data(http.StatusOK, "application/json; charset=utf-8", entry.payload)
		return
	}
	epicMetaCacheMu.RUnlock()

	req, err := http.NewRequestWithContext(c.Request.Context(), http.MethodGet, upstream, nil)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream request error"})
		return
	}
	req.Header.Set("User-Agent", "Mozilla/5.0")

	resp, err := upstreamClient(20 * time.Second).Do(req)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream fetch failed", "detail": err.Error(), "upstream": req.URL.Host})
		return
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(resp.Body)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream read failed"})
		return
	}
	if resp.StatusCode != http.StatusOK {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream status", "status": resp.StatusCode})
		return
	}

	var items []epicMetaItem
	if err := json.Unmarshal(body, &items); err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream parse failed"})
		return
	}
	if len(items) == 0 {
		c.JSON(http.StatusBadGateway, gin.H{"error": "no data"})
		return
	}
	item := items[len(items)-1]

	datePart := ""
	if strings.Contains(item.Date, " ") {
		datePart = strings.SplitN(item.Date, " ", 2)[0]
	} else {
		datePart = item.Date
	}

	out, _ := json.Marshal(gin.H{
		"product":   product,
		"image":     item.Image,
		"timestamp": item.Date,
		"date":      datePart,
		"thumb_url": fmt.Sprintf("/api/v1/epic/thumb?product=%s&date=%s&image=%s", url.QueryEscape(product), url.QueryEscape(datePart), url.QueryEscape(item.Image)),
	})

	c.Writer.Header().Set("Cache-Control", "public, max-age=300")
	c.Data(http.StatusOK, "application/json; charset=utf-8", out)

	epicMetaCacheMu.Lock()
	if len(epicMetaCache) > 20 {
		epicMetaCache = map[string]epicCacheEntry{}
	}
	epicMetaCache[product] = epicCacheEntry{expiresAt: now.Add(5 * time.Minute), payload: out}
	epicMetaCacheMu.Unlock()
}

func handleEPICThumb(c *gin.Context) {
	product := strings.ToLower(strings.TrimSpace(c.Query("product")))
	date := strings.TrimSpace(c.Query("date"))
	imageName := strings.TrimSpace(c.Query("image"))
	if _, ok := epicProductEndpoint(product); !ok {
		c.JSON(http.StatusBadRequest, gin.H{"error": "invalid product"})
		return
	}
	if date == "" || imageName == "" {
		c.JSON(http.StatusBadRequest, gin.H{"error": "missing date/image"})
		return
	}

	parts := strings.Split(date, "-")
	if len(parts) != 3 {
		c.JSON(http.StatusBadRequest, gin.H{"error": "invalid date"})
		return
	}

	key := fmt.Sprintf("%s|%s|%s", product, date, imageName)
	now := time.Now()
	epicThumbCacheMu.RLock()
	if entry, ok := epicThumbCache[key]; ok && now.Before(entry.expiresAt) {
		epicThumbCacheMu.RUnlock()
		ct := entry.contentType
		if ct == "" {
			ct = "image/jpeg"
		}
		c.Writer.Header().Set("Cache-Control", "public, max-age=3600")
		c.Data(http.StatusOK, ct, entry.payload)
		return
	}
	epicThumbCacheMu.RUnlock()

	tryURLs := []string{
		fmt.Sprintf("https://epic.gsfc.nasa.gov/archive/%s/%s/%s/%s/jpg/%s.jpg", product, parts[0], parts[1], parts[2], imageName),
		fmt.Sprintf("https://epic.gsfc.nasa.gov/archive/%s/%s/%s/%s/png/%s.png", product, parts[0], parts[1], parts[2], imageName),
	}

	var body []byte
	var ct string
	var lastErr error
	for _, u := range tryURLs {
		req, err := http.NewRequestWithContext(c.Request.Context(), http.MethodGet, u, nil)
		if err != nil {
			lastErr = err
			continue
		}
		req.Header.Set("User-Agent", "Mozilla/5.0")
		resp, err := upstreamClient(25 * time.Second).Do(req)
		if err != nil {
			lastErr = err
			continue
		}
		b, err := io.ReadAll(resp.Body)
		_ = resp.Body.Close()
		if err != nil {
			lastErr = err
			continue
		}
		if resp.StatusCode != http.StatusOK {
			lastErr = fmt.Errorf("upstream status %d", resp.StatusCode)
			continue
		}
		body = b
		ct = resp.Header.Get("Content-Type")
		break
	}
	if len(body) == 0 {
		msg := "upstream fetch failed"
		detail := ""
		if lastErr != nil {
			detail = lastErr.Error()
		}
		c.JSON(http.StatusBadGateway, gin.H{"error": msg, "detail": detail, "upstream": "epic.gsfc.nasa.gov"})
		return
	}
	if ct == "" {
		ct = "image/jpeg"
	}

	c.Writer.Header().Set("Cache-Control", "public, max-age=3600")
	c.Data(http.StatusOK, ct, body)

	epicThumbCacheMu.Lock()
	if len(epicThumbCache) > 200 {
		epicThumbCache = map[string]inariskCacheEntry{}
	}
	epicThumbCache[key] = inariskCacheEntry{expiresAt: now.Add(2 * time.Hour), payload: body, contentType: ct}
	epicThumbCacheMu.Unlock()
}

type openMeteoForecastResponse struct {
	Latitude  float64 `json:"latitude"`
	Longitude float64 `json:"longitude"`
	Timezone  string  `json:"timezone"`
	Hourly    struct {
		Time               []string  `json:"time"`
		Precipitation      []float64 `json:"precipitation"`
		Evapotranspiration []float64 `json:"evapotranspiration"`
		SoilMoisture9To27  []float64 `json:"soil_moisture_9_to_27cm"`
		SoilMoisture27To81 []float64 `json:"soil_moisture_27_to_81cm"`
	} `json:"hourly"`
}

func handleHydro(c *gin.Context) {
	lat, err1 := strconv.ParseFloat(strings.TrimSpace(c.Query("lat")), 64)
	lon, err2 := strconv.ParseFloat(strings.TrimSpace(c.Query("lon")), 64)
	if err1 != nil || err2 != nil || lat < -90 || lat > 90 || lon < -180 || lon > 180 {
		c.JSON(http.StatusBadRequest, gin.H{"error": "invalid lat/lon"})
		return
	}

	key := fmt.Sprintf("%.4f,%.4f", lat, lon)
	now := time.Now().UTC()

	hydroCacheMu.RLock()
	if entry, ok := hydroCache[key]; ok && now.Before(entry.expiresAt) {
		hydroCacheMu.RUnlock()
		c.Data(http.StatusOK, "application/json; charset=utf-8", entry.payload)
		return
	}
	hydroCacheMu.RUnlock()

	params := url.Values{}
	params.Set("latitude", fmt.Sprintf("%.6f", lat))
	params.Set("longitude", fmt.Sprintf("%.6f", lon))
	params.Set("hourly", "precipitation,evapotranspiration,soil_moisture_9_to_27cm,soil_moisture_27_to_81cm")
	params.Set("timezone", "Asia/Jakarta")
	params.Set("past_days", "8")
	params.Set("forecast_days", "1")

	u := url.URL{
		Scheme:   "https",
		Host:     "api.open-meteo.com",
		Path:     "/v1/forecast",
		RawQuery: params.Encode(),
	}

	req, err := http.NewRequestWithContext(c.Request.Context(), http.MethodGet, u.String(), nil)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream request error"})
		return
	}
	req.Header.Set("User-Agent", "Mozilla/5.0")

	client := &http.Client{Timeout: 20 * time.Second}
	resp, err := client.Do(req)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream fetch failed"})
		return
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(resp.Body)
	if err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream read failed"})
		return
	}
	if resp.StatusCode != http.StatusOK {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream status", "status": resp.StatusCode})
		return
	}

	var om openMeteoForecastResponse
	if err := json.Unmarshal(body, &om); err != nil {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream json invalid"})
		return
	}

	lastTime, ok := parseLastOpenMeteoTime(om.Hourly.Time)
	if !ok {
		c.JSON(http.StatusBadGateway, gin.H{"error": "upstream time invalid"})
		return
	}
	r24 := sumSince(om.Hourly.Time, om.Hourly.Precipitation, lastTime.Add(-24*time.Hour))
	r72 := sumSince(om.Hourly.Time, om.Hourly.Precipitation, lastTime.Add(-72*time.Hour))
	r7d := sumSince(om.Hourly.Time, om.Hourly.Precipitation, lastTime.Add(-168*time.Hour))
	et24 := sumSince(om.Hourly.Time, om.Hourly.Evapotranspiration, lastTime.Add(-24*time.Hour))

	sm927 := lastValid(om.Hourly.SoilMoisture9To27)
	sm2781 := lastValid(om.Hourly.SoilMoisture27To81)

	riskScore, riskLevel := computeLandslideRisk(r72, sm927)

	startDate := ""
	endDate := ""
	if len(om.Hourly.Time) > 0 {
		startDate = strings.SplitN(om.Hourly.Time[0], "T", 2)[0]
		endDate = strings.SplitN(om.Hourly.Time[len(om.Hourly.Time)-1], "T", 2)[0]
	}

	out := gin.H{
		"source":              "open-meteo",
		"lat":                 lat,
		"lon":                 lon,
		"timezone":            "Asia/Jakarta",
		"range":               gin.H{"start_date": startDate, "end_date": endDate},
		"rain_24h_mm":         r24,
		"rain_72h_mm":         r72,
		"rain_7d_mm":          r7d,
		"et_24h_mm":           et24,
		"soil_moisture_9_27":  sm927,
		"soil_moisture_27_81": sm2781,
		"risk_score":          riskScore,
		"risk_level":          riskLevel,
		"updated_at":          time.Now(),
	}

	payload, _ := json.Marshal(out)
	hydroCacheMu.Lock()
	hydroCache[key] = hydroCacheEntry{expiresAt: now.Add(10 * time.Minute), payload: payload}
	hydroCacheMu.Unlock()

	c.Data(http.StatusOK, "application/json; charset=utf-8", payload)
}

func parseLastOpenMeteoTime(times []string) (time.Time, bool) {
	for i := len(times) - 1; i >= 0; i-- {
		t, err := time.Parse("2006-01-02T15:04", times[i])
		if err == nil {
			return t, true
		}
	}
	return time.Time{}, false
}

func sumSince(times []string, vals []float64, since time.Time) float64 {
	sum := 0.0
	n := len(times)
	if len(vals) < n {
		n = len(vals)
	}
	for i := 0; i < n; i++ {
		t, err := time.Parse("2006-01-02T15:04", times[i])
		if err != nil {
			continue
		}
		if t.Before(since) {
			continue
		}
		sum += vals[i]
	}
	return round1(sum)
}

func lastValid(vals []float64) float64 {
	for i := len(vals) - 1; i >= 0; i-- {
		v := vals[i]
		if v == 0 {
			continue
		}
		return round3(v)
	}
	return 0
}

func computeLandslideRisk(rain72mm float64, soilMoisture927 float64) (int, string) {
	rainScore := clamp01(rain72mm / 120.0)
	smScore := clamp01((soilMoisture927 - 0.20) / 0.25)
	score := int(round0((0.65*rainScore + 0.35*smScore) * 100.0))
	if score >= 70 {
		return score, "High"
	}
	if score >= 40 {
		return score, "Medium"
	}
	return score, "Low"
}

func clamp01(v float64) float64 {
	if v < 0 {
		return 0
	}
	if v > 1 {
		return 1
	}
	return v
}

func round0(v float64) float64 {
	if v < 0 {
		return float64(int(v - 0.5))
	}
	return float64(int(v + 0.5))
}

func round1(v float64) float64 {
	return float64(int(v*10.0+0.5)) / 10.0
}

func round3(v float64) float64 {
	return float64(int(v*1000.0+0.5)) / 1000.0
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
	raw, err := c.GetRawData()
	if err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": "Invalid request body"})
		return
	}

	var fields map[string]json.RawMessage
	_ = json.Unmarshal(raw, &fields)

	var data TelemetryData
	if err := json.Unmarshal(raw, &data); err != nil {
		c.JSON(http.StatusBadRequest, gin.H{"error": err.Error()})
		return
	}

	if data.DeviceID == "" {
		c.JSON(http.StatusBadRequest, gin.H{"error": "device_id is required"})
		return
	}

	measurementKeys := []string{
		"water_level", "vibration", "tilt", "battery", "soil_moisture", "temperature", "infrared", "relay_state",
		"distance_cm",
		"gps_lat", "gps_lon", "gps_sats", "gps_hdop", "gps_alt_m", "gps_speed_kmh", "gps_course_deg", "gps_shift_m",
		"bmp_temp_c", "bmp_pressure_hpa", "bmp_alt_m", "bme_humidity_rh", "light_lux",
	}
	hasMeasurement := false
	for _, k := range measurementKeys {
		if _, ok := fields[k]; ok {
			hasMeasurement = true
			break
		}
	}
	if !hasMeasurement {
		c.JSON(http.StatusBadRequest, gin.H{"error": "No telemetry fields provided"})
		return
	}

	if strings.Contains(strings.ToUpper(data.DeviceID), "SOIL") {
		if _, ok := fields["soil_moisture"]; !ok {
			c.JSON(http.StatusBadRequest, gin.H{"error": "soil_moisture is required for this device"})
			return
		}
	}

	if telemetryQueue == nil {
		if err := saveTelemetryToDB(data); err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
		c.JSON(http.StatusAccepted, gin.H{"status": "ok", "message": "Telemetry received"})
		return
	}
	select {
	case telemetryQueue <- data:
		c.JSON(http.StatusAccepted, gin.H{"status": "queued", "message": "Telemetry received"})
	default:
		c.JSON(http.StatusServiceUnavailable, gin.H{"error": "Telemetry queue is full"})
	}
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
	if DB_DRIVER == "sqlite" {
		query := `
			SELECT
				d.device_id, d.name, d.village, d.camera_url, d.sensor_types, d.description, d.latitude, d.longitude,
				s.latitude, s.longitude, s.water_level, s.vibration, s.tilt, s.battery, s.soil_moisture,
				s.temperature, s.infrared, s.relay_state, s.distance_cm,
				s.gps_lat, s.gps_lon, s.gps_sats, s.gps_hdop, s.gps_alt_m, s.gps_speed_kmh, s.gps_course_deg, s.gps_shift_m,
				s.bmp_temp_c, s.bmp_pressure_hpa, s.bmp_alt_m, s.bme_humidity_rh, s.light_lux,
				s.timestamp
			FROM devices d
			LEFT JOIN sensor_data s
			ON s.id = (
				SELECT id FROM sensor_data WHERE device_id = d.device_id ORDER BY timestamp DESC LIMIT 1
			)
		`

		var rows *sql.Rows
		var err error
		err = withSQLiteRetry(8, func() error {
			rows, err = db.Query(query)
			return err
		})
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
		defer rows.Close()

		var results []gin.H
		for rows.Next() {
			var devID, name, sensorTypes, description string
			var village, cameraURL sql.NullString
			var devLat, devLon float64

			var lat, lon sql.NullFloat64
			var waterLevel, vibration, tilt, battery, soilMoisture sql.NullFloat64
			var temperature, infrared, relayState, distanceCM sql.NullFloat64
			var gpsLat, gpsLon, gpsSats, gpsHdop, gpsAltM, gpsSpeedKmh, gpsCourseDeg, gpsShiftM sql.NullFloat64
			var bmpTempC, bmpPressureHpa, bmpAltM, bmeHumidityRh, lightLux sql.NullFloat64
			var ts sql.NullTime

			if err := rows.Scan(
				&devID, &name, &village, &cameraURL, &sensorTypes, &description, &devLat, &devLon,
				&lat, &lon, &waterLevel, &vibration, &tilt, &battery, &soilMoisture,
				&temperature, &infrared, &relayState, &distanceCM,
				&gpsLat, &gpsLon, &gpsSats, &gpsHdop, &gpsAltM, &gpsSpeedKmh, &gpsCourseDeg, &gpsShiftM,
				&bmpTempC, &bmpPressureHpa, &bmpAltM, &bmeHumidityRh, &lightLux,
				&ts,
			); err != nil {
				continue
			}

			if ts.Valid {
				results = append(results, gin.H{
					"device_id":        devID,
					"name":             name,
					"village":          village.String,
					"camera_url":       cameraURL.String,
					"sensor_types":     sensorTypes,
					"description":      description,
					"lat":              lat.Float64,
					"lon":              lon.Float64,
					"water_level":      waterLevel.Float64,
					"vibration":        vibration.Float64,
					"tilt":             tilt.Float64,
					"battery":          battery.Float64,
					"soil_moisture":    soilMoisture.Float64,
					"temperature":      temperature.Float64,
					"infrared":         infrared.Float64,
					"relay_state":      relayState.Float64,
					"distance_cm":      distanceCM.Float64,
					"gps_lat":          gpsLat.Float64,
					"gps_lon":          gpsLon.Float64,
					"gps_sats":         gpsSats.Float64,
					"gps_hdop":         gpsHdop.Float64,
					"gps_alt_m":        gpsAltM.Float64,
					"gps_speed_kmh":    gpsSpeedKmh.Float64,
					"gps_course_deg":   gpsCourseDeg.Float64,
					"gps_shift_m":      gpsShiftM.Float64,
					"bmp_temp_c":       bmpTempC.Float64,
					"bmp_pressure_hpa": bmpPressureHpa.Float64,
					"bmp_alt_m":        bmpAltM.Float64,
					"bme_humidity_rh":  bmeHumidityRh.Float64,
					"light_lux":        lightLux.Float64,
					"timestamp":        ts.Time,
					"status":           "Active",
				})
			} else {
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
		if results == nil {
			results = []gin.H{}
		}
		c.JSON(http.StatusOK, results)
		return
	}

	type devRow struct {
		devID       string
		name        string
		village     sql.NullString
		cameraURL   sql.NullString
		sensorTypes string
		description string
		lat         float64
		lon         float64
	}

	var rows *sql.Rows
	var err error
	err = withSQLiteRetry(6, func() error {
		rows, err = db.Query("SELECT device_id, name, village, camera_url, sensor_types, description, latitude, longitude FROM devices")
		return err
	})
	if err != nil {
		err = withSQLiteRetry(6, func() error {
			rows, err = db.Query("SELECT device_id, name, '' as village, '' as camera_url, sensor_types, description, latitude, longitude FROM devices")
			return err
		})
		if err != nil {
			c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
			return
		}
	}

	var devices []devRow
	for rows.Next() {
		var r devRow
		if err := rows.Scan(&r.devID, &r.name, &r.village, &r.cameraURL, &r.sensorTypes, &r.description, &r.lat, &r.lon); err != nil {
			continue
		}
		devices = append(devices, r)
	}
	rows.Close()

	var results []gin.H
	for _, dev := range devices {
		var d TelemetryData
		var timestamp time.Time

		query := "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, relay_state, distance_cm, gps_lat, gps_lon, gps_sats, gps_hdop, gps_alt_m, gps_speed_kmh, gps_course_deg, gps_shift_m, bmp_temp_c, bmp_pressure_hpa, bmp_alt_m, bme_humidity_rh, light_lux, timestamp FROM sensor_data WHERE device_id = ? ORDER BY timestamp DESC LIMIT 1"
		if DB_DRIVER != "sqlite" {
			query = "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, relay_state, distance_cm, gps_lat, gps_lon, gps_sats, gps_hdop, gps_alt_m, gps_speed_kmh, gps_course_deg, gps_shift_m, bmp_temp_c, bmp_pressure_hpa, bmp_alt_m, bme_humidity_rh, light_lux, timestamp FROM sensor_data WHERE device_id = $1 ORDER BY timestamp DESC LIMIT 1"
		}

		err := withSQLiteRetry(6, func() error {
			if DB_DRIVER == "sqlite" {
				return db.QueryRow(query, dev.devID).Scan(
					&d.DeviceID, &d.Latitude, &d.Longitude,
					&d.WaterLevel, &d.Vibration, &d.Tilt, &d.Battery,
					&d.SoilMoisture, &d.Temperature, &d.Infrared, &d.RelayState,
					&d.DistanceCM,
					&d.GPSLat, &d.GPSLon, &d.GPSSats, &d.GPSHdop, &d.GPSAltM, &d.GPSSpeedKmh, &d.GPSCourse, &d.GPSShiftM,
					&d.BMPTempC, &d.BMPPressureHP, &d.BMPAltitudeM,
					&d.BMEHumidityRH,
					&d.LightLux,
					&timestamp,
				)
			}
			return db.QueryRow(query, dev.devID).Scan(
				&d.DeviceID, &d.Latitude, &d.Longitude,
				&d.WaterLevel, &d.Vibration, &d.Tilt, &d.Battery,
				&d.SoilMoisture, &d.Temperature, &d.Infrared, &d.RelayState,
				&d.DistanceCM,
				&d.GPSLat, &d.GPSLon, &d.GPSSats, &d.GPSHdop, &d.GPSAltM, &d.GPSSpeedKmh, &d.GPSCourse, &d.GPSShiftM,
				&d.BMPTempC, &d.BMPPressureHP, &d.BMPAltitudeM,
				&d.BMEHumidityRH,
				&d.LightLux,
				&timestamp,
			)
		})

		if err == nil {
			results = append(results, gin.H{
				"device_id":        d.DeviceID,
				"name":             dev.name,
				"village":          dev.village.String,
				"camera_url":       dev.cameraURL.String,
				"sensor_types":     dev.sensorTypes,
				"description":      dev.description,
				"lat":              d.Latitude,
				"lon":              d.Longitude,
				"water_level":      d.WaterLevel,
				"vibration":        d.Vibration,
				"tilt":             d.Tilt,
				"battery":          d.Battery,
				"soil_moisture":    d.SoilMoisture,
				"temperature":      d.Temperature,
				"infrared":         d.Infrared,
				"relay_state":      d.RelayState,
				"distance_cm":      d.DistanceCM,
				"gps_lat":          d.GPSLat,
				"gps_lon":          d.GPSLon,
				"gps_sats":         d.GPSSats,
				"gps_hdop":         d.GPSHdop,
				"gps_alt_m":        d.GPSAltM,
				"gps_speed_kmh":    d.GPSSpeedKmh,
				"gps_course_deg":   d.GPSCourse,
				"gps_shift_m":      d.GPSShiftM,
				"bmp_temp_c":       d.BMPTempC,
				"bmp_pressure_hpa": d.BMPPressureHP,
				"bmp_alt_m":        d.BMPAltitudeM,
				"bme_humidity_rh":  d.BMEHumidityRH,
				"light_lux":        d.LightLux,
				"timestamp":        timestamp,
				"status":           "Active",
			})
			continue
		}

		results = append(results, gin.H{
			"device_id":    dev.devID,
			"name":         dev.name,
			"village":      dev.village.String,
			"camera_url":   dev.cameraURL.String,
			"sensor_types": dev.sensorTypes,
			"description":  dev.description,
			"lat":          dev.lat,
			"lon":          dev.lon,
			"status":       "Offline",
		})
	}

	if results == nil {
		results = []gin.H{}
	}

	c.JSON(http.StatusOK, results)
}

func handleLogsJSON(c *gin.Context) {
	days, _ := strconv.Atoi(c.DefaultQuery("days", "7"))
	if days <= 0 {
		days = 7
	}
	if days > 365 {
		days = 365
	}
	deviceID := strings.TrimSpace(c.Query("device_id"))
	limit, _ := strconv.Atoi(c.DefaultQuery("limit", "2000"))
	if limit <= 0 {
		limit = 2000
	}
	if limit > 5000 {
		limit = 5000
	}
	offset, _ := strconv.Atoi(c.DefaultQuery("offset", "0"))
	if offset < 0 {
		offset = 0
	}

	since := time.Now().Add(-time.Duration(days) * 24 * time.Hour)

	var rows *sql.Rows
	var err error

	selectCols := "device_id, timestamp, latitude, longitude, water_level, distance_cm, vibration, tilt, battery, soil_moisture, relay_state, gps_lat, gps_lon, gps_sats, gps_hdop, gps_alt_m, gps_speed_kmh, gps_course_deg, gps_shift_m, bmp_temp_c, bmp_pressure_hpa, bmp_alt_m, bme_humidity_rh, light_lux"
	if DB_DRIVER == "sqlite" {
		if deviceID != "" {
			rows, err = db.Query(
				"SELECT "+selectCols+" FROM sensor_data WHERE timestamp >= ? AND device_id = ? ORDER BY timestamp DESC LIMIT ? OFFSET ?",
				since, deviceID, limit, offset,
			)
		} else {
			rows, err = db.Query(
				"SELECT "+selectCols+" FROM sensor_data WHERE timestamp >= ? ORDER BY timestamp DESC LIMIT ? OFFSET ?",
				since, limit, offset,
			)
		}
	} else {
		if deviceID != "" {
			rows, err = db.Query(
				"SELECT "+selectCols+" FROM sensor_data WHERE timestamp >= $1 AND device_id = $2 ORDER BY timestamp DESC LIMIT $3 OFFSET $4",
				since, deviceID, limit, offset,
			)
		} else {
			rows, err = db.Query(
				"SELECT "+selectCols+" FROM sensor_data WHERE timestamp >= $1 ORDER BY timestamp DESC LIMIT $2 OFFSET $3",
				since, limit, offset,
			)
		}
	}
	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
		return
	}
	defer rows.Close()

	type logRow struct {
		DeviceID       string    `json:"device_id"`
		Timestamp      time.Time `json:"timestamp"`
		Latitude       float64   `json:"lat"`
		Longitude      float64   `json:"lon"`
		WaterLevel     float64   `json:"water_level"`
		DistanceCM     float64   `json:"distance_cm"`
		Vibration      float64   `json:"vibration"`
		Tilt           float64   `json:"tilt"`
		Battery        float64   `json:"battery"`
		SoilMoisture   float64   `json:"soil_moisture"`
		RelayState     float64   `json:"relay_state"`
		GPSLat         float64   `json:"gps_lat"`
		GPSLon         float64   `json:"gps_lon"`
		GPSSats        float64   `json:"gps_sats"`
		GPSHdop        float64   `json:"gps_hdop"`
		GPSAltM        float64   `json:"gps_alt_m"`
		GPSSpeedKmh    float64   `json:"gps_speed_kmh"`
		GPSCourseDeg   float64   `json:"gps_course_deg"`
		GPSShiftM      float64   `json:"gps_shift_m"`
		BMPTempC       float64   `json:"bmp_temp_c"`
		BMPPressureHpa float64   `json:"bmp_pressure_hpa"`
		BMPAltM        float64   `json:"bmp_alt_m"`
		BMEHumidityRH  float64   `json:"bme_humidity_rh"`
		LightLux       float64   `json:"light_lux"`
	}

	out := make([]logRow, 0, 256)
	for rows.Next() {
		var r logRow
		err = rows.Scan(
			&r.DeviceID, &r.Timestamp, &r.Latitude, &r.Longitude,
			&r.WaterLevel, &r.DistanceCM, &r.Vibration, &r.Tilt, &r.Battery, &r.SoilMoisture, &r.RelayState,
			&r.GPSLat, &r.GPSLon, &r.GPSSats, &r.GPSHdop, &r.GPSAltM, &r.GPSSpeedKmh, &r.GPSCourseDeg, &r.GPSShiftM,
			&r.BMPTempC, &r.BMPPressureHpa, &r.BMPAltM,
			&r.BMEHumidityRH,
			&r.LightLux,
		)
		if err != nil {
			continue
		}
		out = append(out, r)
	}

	c.JSON(http.StatusOK, out)
}

func handleLogsCSV(c *gin.Context) {
	days, _ := strconv.Atoi(c.DefaultQuery("days", "7"))
	if days <= 0 {
		days = 7
	}
	if days > 365 {
		days = 365
	}
	deviceID := strings.TrimSpace(c.Query("device_id"))

	limit, _ := strconv.Atoi(c.DefaultQuery("limit", "5000"))
	if limit <= 0 {
		limit = 5000
	}
	if limit > 50000 {
		limit = 50000
	}
	offset, _ := strconv.Atoi(c.DefaultQuery("offset", "0"))
	if offset < 0 {
		offset = 0
	}

	since := time.Now().Add(-time.Duration(days) * 24 * time.Hour)

	var rows *sql.Rows
	var err error

	selectCols := "device_id, timestamp, latitude, longitude, water_level, distance_cm, vibration, tilt, battery, soil_moisture, relay_state, gps_lat, gps_lon, gps_sats, gps_hdop, gps_alt_m, gps_speed_kmh, gps_course_deg, gps_shift_m, bmp_temp_c, bmp_pressure_hpa, bmp_alt_m, bme_humidity_rh, light_lux"
	if DB_DRIVER == "sqlite" {
		if deviceID != "" {
			rows, err = db.Query(
				"SELECT "+selectCols+" FROM sensor_data WHERE timestamp >= ? AND device_id = ? ORDER BY timestamp DESC LIMIT ? OFFSET ?",
				since, deviceID, limit, offset,
			)
		} else {
			rows, err = db.Query(
				"SELECT "+selectCols+" FROM sensor_data WHERE timestamp >= ? ORDER BY timestamp DESC LIMIT ? OFFSET ?",
				since, limit, offset,
			)
		}
	} else {
		if deviceID != "" {
			rows, err = db.Query(
				"SELECT "+selectCols+" FROM sensor_data WHERE timestamp >= $1 AND device_id = $2 ORDER BY timestamp DESC LIMIT $3 OFFSET $4",
				since, deviceID, limit, offset,
			)
		} else {
			rows, err = db.Query(
				"SELECT "+selectCols+" FROM sensor_data WHERE timestamp >= $1 ORDER BY timestamp DESC LIMIT $2 OFFSET $3",
				since, limit, offset,
			)
		}
	}
	if err != nil {
		c.String(http.StatusInternalServerError, err.Error())
		return
	}
	defer rows.Close()

	c.Header("Content-Type", "text/csv; charset=utf-8")
	c.Header("Content-Disposition", "attachment; filename=\"sensor-logs.csv\"")
	w := csv.NewWriter(c.Writer)
	_ = w.Write([]string{
		"device_id", "timestamp", "lat", "lon",
		"water_level", "distance_cm", "vibration", "tilt", "battery", "soil_moisture", "relay_state",
		"gps_lat", "gps_lon", "gps_sats", "gps_hdop", "gps_alt_m", "gps_speed_kmh", "gps_course_deg", "gps_shift_m",
		"bmp_temp_c", "bmp_pressure_hpa", "bmp_alt_m",
		"bme_humidity_rh",
		"light_lux",
	})

	for rows.Next() {
		var deviceID string
		var ts time.Time
		var lat, lon float64
		var waterLevel, distanceCM, vibration, tilt, battery, soilMoisture, relayState float64
		var gpsLat, gpsLon, gpsSats, gpsHdop, gpsAltM, gpsSpeedKmh, gpsCourseDeg, gpsShiftM float64
		var bmpTempC, bmpPressureHpa, bmpAltM, bmeHumidityRH, lightLux float64

		err = rows.Scan(
			&deviceID, &ts, &lat, &lon,
			&waterLevel, &distanceCM, &vibration, &tilt, &battery, &soilMoisture, &relayState,
			&gpsLat, &gpsLon, &gpsSats, &gpsHdop, &gpsAltM, &gpsSpeedKmh, &gpsCourseDeg, &gpsShiftM,
			&bmpTempC, &bmpPressureHpa, &bmpAltM,
			&bmeHumidityRH,
			&lightLux,
		)
		if err != nil {
			continue
		}
		_ = w.Write([]string{
			deviceID,
			ts.Format(time.RFC3339),
			strconv.FormatFloat(lat, 'f', 6, 64),
			strconv.FormatFloat(lon, 'f', 6, 64),
			strconv.FormatFloat(waterLevel, 'f', -1, 64),
			strconv.FormatFloat(distanceCM, 'f', -1, 64),
			strconv.FormatFloat(vibration, 'f', -1, 64),
			strconv.FormatFloat(tilt, 'f', -1, 64),
			strconv.FormatFloat(battery, 'f', -1, 64),
			strconv.FormatFloat(soilMoisture, 'f', -1, 64),
			strconv.FormatFloat(relayState, 'f', -1, 64),
			strconv.FormatFloat(gpsLat, 'f', 6, 64),
			strconv.FormatFloat(gpsLon, 'f', 6, 64),
			strconv.FormatFloat(gpsSats, 'f', -1, 64),
			strconv.FormatFloat(gpsHdop, 'f', -1, 64),
			strconv.FormatFloat(gpsAltM, 'f', -1, 64),
			strconv.FormatFloat(gpsSpeedKmh, 'f', -1, 64),
			strconv.FormatFloat(gpsCourseDeg, 'f', -1, 64),
			strconv.FormatFloat(gpsShiftM, 'f', -1, 64),
			strconv.FormatFloat(bmpTempC, 'f', -1, 64),
			strconv.FormatFloat(bmpPressureHpa, 'f', -1, 64),
			strconv.FormatFloat(bmpAltM, 'f', -1, 64),
			strconv.FormatFloat(bmeHumidityRH, 'f', -1, 64),
			strconv.FormatFloat(lightLux, 'f', -1, 64),
		})
	}
	w.Flush()
}

// handleGetHistory gets the last 50 data points for a device
func handleGetHistory(c *gin.Context) {
	deviceID := c.Param("device_id")

	var rows *sql.Rows
	var err error

	days, _ := strconv.Atoi(c.DefaultQuery("days", "2"))
	if days <= 0 {
		days = 2
	}
	if days > 2 {
		days = 2
	}
	limit, _ := strconv.Atoi(c.DefaultQuery("limit", "2000"))
	if limit <= 0 {
		limit = 2000
	}
	if limit > 5000 {
		limit = 5000
	}
	since := time.Now().Add(time.Duration(-days) * 24 * time.Hour)

	query := "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, relay_state, distance_cm, gps_lat, gps_lon, gps_sats, gps_hdop, gps_alt_m, gps_speed_kmh, gps_course_deg, gps_shift_m, bmp_temp_c, bmp_pressure_hpa, bmp_alt_m, bme_humidity_rh, light_lux, timestamp FROM sensor_data WHERE device_id = ? AND timestamp >= ? ORDER BY timestamp DESC LIMIT ?"
	if DB_DRIVER != "sqlite" {
		query = "SELECT device_id, latitude, longitude, water_level, vibration, tilt, battery, soil_moisture, temperature, infrared, relay_state, distance_cm, gps_lat, gps_lon, gps_sats, gps_hdop, gps_alt_m, gps_speed_kmh, gps_course_deg, gps_shift_m, bmp_temp_c, bmp_pressure_hpa, bmp_alt_m, bme_humidity_rh, light_lux, timestamp FROM sensor_data WHERE device_id = $1 AND timestamp >= $2 ORDER BY timestamp DESC LIMIT $3"
	}

	err = withSQLiteRetry(6, func() error {
		rows, err = db.Query(query, deviceID, since, limit)
		return err
	})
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

		err = rows.Scan(
			&d.DeviceID, &d.Latitude, &d.Longitude,
			&d.WaterLevel, &d.Vibration, &d.Tilt, &d.Battery,
			&d.SoilMoisture, &d.Temperature, &d.Infrared, &d.RelayState,
			&d.DistanceCM,
			&d.GPSLat, &d.GPSLon, &d.GPSSats, &d.GPSHdop, &d.GPSAltM, &d.GPSSpeedKmh, &d.GPSCourse, &d.GPSShiftM,
			&d.BMPTempC, &d.BMPPressureHP, &d.BMPAltitudeM,
			&d.BMEHumidityRH,
			&d.LightLux,
			&timestamp,
		)
		if err != nil {
			continue
		}

		history = append(history, gin.H{
			"water_level":      d.WaterLevel,
			"vibration":        d.Vibration,
			"tilt":             d.Tilt,
			"battery":          d.Battery,
			"soil_moisture":    d.SoilMoisture,
			"temperature":      d.Temperature,
			"infrared":         d.Infrared,
			"relay_state":      d.RelayState,
			"distance_cm":      d.DistanceCM,
			"gps_lat":          d.GPSLat,
			"gps_lon":          d.GPSLon,
			"gps_sats":         d.GPSSats,
			"gps_hdop":         d.GPSHdop,
			"gps_alt_m":        d.GPSAltM,
			"gps_speed_kmh":    d.GPSSpeedKmh,
			"gps_course_deg":   d.GPSCourse,
			"gps_shift_m":      d.GPSShiftM,
			"bmp_temp_c":       d.BMPTempC,
			"bmp_pressure_hpa": d.BMPPressureHP,
			"bmp_alt_m":        d.BMPAltitudeM,
			"bme_humidity_rh":  d.BMEHumidityRH,
			"light_lux":        d.LightLux,
			"timestamp":        timestamp,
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
