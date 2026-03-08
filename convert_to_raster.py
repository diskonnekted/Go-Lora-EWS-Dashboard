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

print("Loading GeoJSON... (This might take a while for large files)")
try:
    gdf = gpd.read_file(INPUT_GEOJSON)
    print(f"Loaded {len(gdf)} features.")
except Exception as e:
    print(f"Error loading GeoJSON: {e}")
    exit(1)

# Ensure 'HEIGHT' or 'ELEVATION' column exists
elev_col = None
for col in ['HEIGHT', 'ELEVATION', 'height', 'elevation', 'ele']:
    if col in gdf.columns:
        elev_col = col
        break

if not elev_col:
    print("Error: Could not find elevation column in GeoJSON.")
    print("Available columns:", gdf.columns)
    exit(1)

print(f"Using elevation column: {elev_col}")

# Determine Bounds
minx, miny, maxx, maxy = gdf.total_bounds
print(f"Bounds: {minx}, {miny}, {maxx}, {maxy}")

# Create Grid
width = int((maxx - minx) / RESOLUTION)
height = int((maxy - miny) / RESOLUTION)
print(f"Grid Size: {width} x {height}")

transform = from_origin(minx, maxy, RESOLUTION, RESOLUTION)

# Rasterize
# We use rasterio.features.rasterize to burn vector values into raster
from rasterio.features import rasterize
from rasterio.fill import fillnodata

# Prepare shapes ((geometry, value), ...)
shapes = ((geom, value) for geom, value in zip(gdf.geometry, gdf[elev_col]))

print("Rasterizing... (Burning vector data to grid)")
# Use a specific NODATA value for background
NODATA_VAL = -9999
image = rasterize(
    shapes,
    out_shape=(height, width),
    transform=transform,
    fill=NODATA_VAL, # Background is NODATA
    all_touched=True, # Ensure lines touch pixels
    dtype='float32'
)

# Interpolate / Fill NoData
print("Interpolating... (Filling gaps between contour lines)")
# max_search_distance in pixels. 
# Resolution is 0.0001 deg (~11m). 
# If contours are ~50m apart, we need search dist > 5 px. Let's use 100 px (~1km) to be safe.
mask = (image != NODATA_VAL)
image_filled = fillnodata(image, mask=mask, max_search_distance=100.0, smoothing_iterations=0)

# Save to GeoTIFF
print(f"Saving to {OUTPUT_TIFF}...")
with rasterio.open(
    OUTPUT_TIFF,
    'w',
    driver='GTiff',
    height=height,
    width=width,
    count=1,
    dtype=image_filled.dtype,
    crs=gdf.crs,
    transform=transform,
    nodata=NODATA_VAL
) as dst:
    dst.write(image_filled, 1)

print("Done! Raster created successfully with interpolation.")
