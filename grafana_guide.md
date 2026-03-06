# Grafana Dashboard Configuration Guide

## 1. Add Data Source
1. Go to **Configuration > Data Sources**.
2. Click **Add data source** and select **PostgreSQL**.
3. Configure the connection:
   - **Host**: `localhost:5432`
   - **Database**: `ews_db`
   - **User**: `postgres`
   - **Password**: `password` (or whatever you set)
   - **SSL Mode**: `disable`
4. Click **Save & Test**.

## 2. Create Geomap Panel
1. Create a new Dashboard.
2. Add a new Panel and select **Geomap** as the visualization.
3. In the **Query** editor, select your PostgreSQL data source.
4. Use the following SQL query:

```sql
SELECT
  timestamp AS "time",
  latitude,
  longitude,
  water_level,
  vibration,
  device_id
FROM sensor_data
WHERE $__timeFilter(timestamp)
ORDER BY timestamp DESC
```

5. **Format as**: Table

## 3. Configure Map Layers & Data
1. In the **Panel options** (right sidebar):
   - **Location mode**: Auto (or manually select "Coords" and map Latitude/Longitude fields).
2. **Data layer**:
   - **Color**: Select `water_level` or `vibration`.
   - **Symbol**: Circle (or use an icon).
   - **Size**: Scale by value (optional).

## 4. Thresholds & Colors (Traffic Light System)
1. Go to **Thresholds** section.
2. Set the logic based on your sensor range (e.g., Water Level):
   - **Green (Safe)**: Base (0)
   - **Yellow (Warning)**: 500 (Example value)
   - **Red (Critical)**: 800 (Example value)
3. Ensure the **Color scheme** is set to "From thresholds" to visualize the alert status on the map.

## 5. Alerts Panel (Optional)
To display a list of recent alerts:
1. Add another panel (Table visualization).
2. Query:
```sql
SELECT
  timestamp,
  device_id,
  alert_type,
  message
FROM alerts
WHERE $__timeFilter(timestamp)
ORDER BY timestamp DESC
LIMIT 50
```
