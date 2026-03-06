-- PostgreSQL Schema for EWS Sensor Data

-- Create a table optimized for time-series data
CREATE TABLE IF NOT EXISTS sensor_data (
    id SERIAL PRIMARY KEY,
    device_id VARCHAR(50) NOT NULL,
    latitude DOUBLE PRECISION NOT NULL,
    longitude DOUBLE PRECISION NOT NULL,
    water_level DOUBLE PRECISION NOT NULL,
    vibration DOUBLE PRECISION NOT NULL,
    battery DOUBLE PRECISION NOT NULL,
    timestamp TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP
);

-- Index on timestamp for faster time-range queries (Grafana)
CREATE INDEX idx_sensor_data_timestamp ON sensor_data (timestamp DESC);

-- Index on device_id for filtering by device
CREATE INDEX idx_sensor_data_device_id ON sensor_data (device_id);

-- Create a table for alerts (immediate priority)
CREATE TABLE IF NOT EXISTS alerts (
    id SERIAL PRIMARY KEY,
    device_id VARCHAR(50) NOT NULL,
    alert_type VARCHAR(50) NOT NULL,
    message TEXT NOT NULL,
    latitude DOUBLE PRECISION NOT NULL,
    longitude DOUBLE PRECISION NOT NULL,
    timestamp TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP
);

-- Index on timestamp for alerts
CREATE INDEX idx_alerts_timestamp ON alerts (timestamp DESC);
