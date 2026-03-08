from flask import Flask, request, jsonify
import math
import numpy as np

app = Flask(__name__)

# --- Configuration ---
# Assuming Frequency = 915 MHz (LoRa Indo/Asia)
DEFAULT_FREQ_MHZ = 915 

def calculate_distance(lat1, lon1, lat2, lon2):
    """
    Haversine formula to calculate distance between two points in km
    """
    R = 6371 # Earth radius in km
    dLat = math.radians(lat2 - lat1)
    dLon = math.radians(lon2 - lon1)
    a = math.sin(dLat/2) * math.sin(dLat/2) + \
        math.cos(math.radians(lat1)) * math.cos(math.radians(lat2)) * \
        math.sin(dLon/2) * math.sin(dLon/2)
    c = 2 * math.atan2(math.sqrt(a), math.sqrt(1-a))
    return R * c

def calculate_fresnel_radius(d1_km, d2_km, freq_mhz):
    """
    Calculate 1st Fresnel Zone radius (in meters) at a specific point
    d1: distance from transmitter (km)
    d2: distance from receiver (km)
    freq_mhz: frequency in MHz
    """
    # Formula uses GHz, so convert MHz -> GHz
    freq_ghz = freq_mhz / 1000.0
    
    # Formula: Fn = 17.32 * sqrt((d1 * d2) / ((d1 + d2) * freq_ghz))
    if (d1_km + d2_km) == 0 or freq_ghz == 0: return 0
    return 17.32 * math.sqrt((d1_km * d2_km) / ((d1_km + d2_km) * freq_ghz))

import json
import numpy as np
import rasterio
from rasterio.transform import from_origin
from shapely.geometry import shape, Point
import geopandas as gpd

# Configuration
INPUT_GEOJSON = 'data/optimized/kontur-banjarnegara.geojson'
OUTPUT_TIFF = 'data/elevation.tif'
RESOLUTION = 0.0001 # ~10-11 meters per pixel (Fine resolution)

# Initialize Raster (Global Variable)
elevation_src = None

def init_raster():
    global elevation_src
    try:
        elevation_src = rasterio.open(OUTPUT_TIFF)
        print(f"Loaded Elevation Raster: {OUTPUT_TIFF}")
    except Exception as e:
        print(f"Warning: Could not load {OUTPUT_TIFF}. Using dummy terrain. Error: {e}")

def get_elevation(lat, lon):
    """
    Get elevation from Raster at specific coordinate
    """
    if elevation_src:
        try:
            # Check if coord is within bounds
            if (lon < elevation_src.bounds.left or lon > elevation_src.bounds.right or
                lat < elevation_src.bounds.bottom or lat > elevation_src.bounds.top):
                print(f"Debug: Coord ({lat}, {lon}) OUT OF BOUNDS. Raster Bounds: {elevation_src.bounds}")
                return 0

            # Sample the raster at the given coordinates
            # index returns (row, col)
            row, col = elevation_src.index(lon, lat)
            
            # Check bounds manually
            if row < 0 or col < 0 or row >= elevation_src.height or col >= elevation_src.width:
                print(f"Debug: Coord ({lat}, {lon}) is out of bounds (Row:{row}, Col:{col})")
                return 0

            # Read the value
            window = rasterio.windows.Window(col, row, 1, 1)
            val = elevation_src.read(1, window=window)
            
            if val.size > 0:
                h = float(val[0][0])
                # Filter weird values (nodata often -9999 or very large neg/pos)
                if h > -500 and h < 9000: 
                    return h
                else:
                    print(f"Debug: Invalid height value {h} at ({lat}, {lon})")
        except Exception as e:
            print(f"Debug: Error reading raster at ({lat}, {lon}): {e}")
            
    return 0 # Default if no data

# LoRa Parameters (Default)
TX_POWER_DBM = 20    # 100mW (Standard LoRa Module)
TX_GAIN_DBI = 2      # Standard Dipole Antenna
RX_GAIN_DBI = 2      # Standard Dipole Antenna
LORA_SENSITIVITY = -137 # SF12, 125kHz (Long Range Mode)
CABLE_LOSS_DB = 1    # Loss in connectors/cables

def calculate_fspl(distance_km, freq_mhz):
    """
    Calculate Free Space Path Loss (FSPL) in dB
    FSPL = 20*log10(d) + 20*log10(f) + 32.44
    """
    if distance_km <= 0: return 0
    return 20 * math.log10(distance_km) + 20 * math.log10(freq_mhz) + 32.44

@app.route('/calculate-los', methods=['POST'])
def calculate_los():
    """
    Input JSON:
    {
        "point1": {"lat": -7.40, "lon": 109.70, "h": 500},
        "point2": {"lat": -7.42, "lon": 109.72, "h": 450},
        "freq_mhz": 915 (optional),
        "tx_power_dbm": 20 (optional),
        "tx_gain_dbi": 2 (optional),
        "rx_gain_dbi": 2 (optional)
    }
    """
    try:
        data = request.json
        p1 = data['point1']
        p2 = data['point2']
        freq = data.get('freq_mhz', DEFAULT_FREQ_MHZ)
        
        # Link Budget Params
        tx_power = data.get('tx_power_dbm', TX_POWER_DBM)
        tx_gain = data.get('tx_gain_dbi', TX_GAIN_DBI)
        rx_gain = data.get('rx_gain_dbi', RX_GAIN_DBI)

        # 1. Calculate Total Distance
        total_dist_km = calculate_distance(p1['lat'], p1['lon'], p2['lat'], p2['lon'])
        
        # 2. Get Ground Elevation at Start and End Points
        elev_p1 = get_elevation(p1['lat'], p1['lon'])
        elev_p2 = get_elevation(p2['lat'], p2['lon'])

        # Total Height = Ground Elevation (MDPL) + Antenna Height (Input 'h')
        total_h1 = elev_p1 + p1['h']
        total_h2 = elev_p2 + p2['h']

        # 3. Sample Terrain along the path
        steps = int((total_dist_km * 1000) / 50) 
        if steps < 10: steps = 10
        if steps > 500: steps = 500 
        
        obstructions = []
        path_data = [] 
        is_clear = True
        min_clearance = 999.0
        
        # Diffraction Loss Accumulator (Simple Knife-Edge approximation)
        diffraction_loss_db = 0.0

        lats = np.linspace(p1['lat'], p2['lat'], steps)
        lons = np.linspace(p1['lon'], p2['lon'], steps)

        for i in range(steps):
            fraction = i / steps
            d1 = total_dist_km * fraction
            d2 = total_dist_km * (1 - fraction)
            
            curr_lat = lats[i]
            curr_lon = lons[i]
            
            h_los = total_h1 + (total_h2 - total_h1) * fraction
            f_radius = calculate_fresnel_radius(d1, d2, freq)
            terrain_h = get_elevation(curr_lat, curr_lon)
            
            # Check Clearance
            clearance = h_los - terrain_h
            required_clearance = f_radius * 0.6
            
            # Calculate simple obstruction loss if terrain blocks Fresnel Zone
            if clearance < required_clearance:
                # Obstruction severity factor
                penetration = required_clearance - clearance
                # LoRa is robust, but deep obstruction kills it.
                # Simple model: if clearance < 0 (blocked line of sight), add heavy loss
                # If 0 < clearance < 0.6*F1 (grazing), add light loss
                
                if clearance < 0:
                    is_clear = False
                    # Major obstruction (Hill/Mountain)
                    # Add ~10-20dB loss per major obstruction point (simplified)
                    # We limit total diffraction loss to avoid unrealistic values
                    if diffraction_loss_db < 40: 
                        diffraction_loss_db += 0.5 # Accumulate small losses for wide obstacles
                else:
                    # Grazing Fresnel Zone
                    if diffraction_loss_db < 10:
                        diffraction_loss_db += 0.1

                obstructions.append({
                    "distance_km": round(d1, 3),
                    "terrain_h": round(terrain_h, 2)
                })
            
            if clearance < min_clearance:
                min_clearance = clearance

            path_data.append({
                "distance_km": round(d1, 3),
                "terrain_h": round(terrain_h, 2),
                "los_h": round(h_los, 2),
                "fresnel_upper": round(h_los + f_radius, 2),
                "fresnel_lower": round(h_los - f_radius, 2)
            })

        # --- Link Budget Calculation ---
        fspl = calculate_fspl(total_dist_km, freq)
        total_loss = fspl + diffraction_loss_db + CABLE_LOSS_DB
        rssi = tx_power + tx_gain + rx_gain - total_loss
        
        # LoRa Signal Quality Assessment
        # Sensitivity at SF12/125kHz is approx -137 dBm
        # Margin = RSSI - Sensitivity
        margin = rssi - LORA_SENSITIVITY
        
        signal_quality = "No Signal"
        if margin > 20: signal_quality = "Excellent"
        elif margin > 10: signal_quality = "Good"
        elif margin > 0: signal_quality = "Weak/Fair"
        else: signal_quality = "No Signal"

        return jsonify({
            "status": "success",
            "total_distance_km": round(total_dist_km, 3),
            "start_point": {"ground_elev": elev_p1, "antenna_h": p1['h'], "total_h": total_h1},
            "end_point": {"ground_elev": elev_p2, "antenna_h": p2['h'], "total_h": total_h2},
            "is_line_of_sight_clear": is_clear,
            "min_clearance_m": round(min_clearance, 2),
            "obstructions": obstructions,
            "path_profile": path_data,
            "lora_analysis": {
                "rssi_dbm": round(rssi, 1),
                "fspl_db": round(fspl, 1),
                "diffraction_loss_db": round(diffraction_loss_db, 1),
                "link_margin_db": round(margin, 1),
                "signal_quality": signal_quality,
                "sensitivity_dbm": LORA_SENSITIVITY
            }
        })

    except Exception as e:
        return jsonify({"status": "error", "message": str(e)}), 400

if __name__ == '__main__':
    init_raster() # Load Raster on startup
    print("Starting Python LoS Service on port 5000...")
    app.run(port=5000, debug=True)
