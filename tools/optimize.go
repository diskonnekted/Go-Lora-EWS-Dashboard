package main

import (
	"encoding/json"
	"fmt"
	"io/ioutil"
	"math"
	"os"
	"path/filepath"
	"strings"
)

// GeoJSON structures
type FeatureCollection struct {
	Type     string    `json:"type"`
	Name     string    `json:"name,omitempty"`
	Crs      *CRS      `json:"crs,omitempty"`
	Features []Feature `json:"features"`
}

type CRS struct {
	Type       string                 `json:"type"`
	Properties map[string]interface{} `json:"properties"`
}

type Feature struct {
	Type       string                 `json:"type"`
	Properties map[string]interface{} `json:"properties"`
	Geometry   Geometry               `json:"geometry"`
}

type Geometry struct {
	Type        string      `json:"type"`
	Coordinates interface{} `json:"coordinates"`
}

func main() {
	files := []string{
		"data/kontur-banjarnegara.geojson",
		"data/buildings_banjarnegara.geojson",
		"data/jalan.geojson",
		"data/tanah-jateng.geojson",
	}

	// Ensure output directory exists
	os.MkdirAll("data/optimized", 0755)

	for _, file := range files {
		processFile(file)
	}
}

func processFile(filePath string) {
	fmt.Printf("Processing %s...\n", filePath)

	// Read file
	data, err := ioutil.ReadFile(filePath)
	if err != nil {
		fmt.Printf("Error reading %s: %v\n", filePath, err)
		return
	}

	var fc FeatureCollection
	if err := json.Unmarshal(data, &fc); err != nil {
		fmt.Printf("Error parsing JSON: %v\n", err)
		return
	}

	// Optimize features
	optimizedFeatures := make([]Feature, 0, len(fc.Features))
	for _, f := range fc.Features {
		// 1. Filter Properties
		newProps := make(map[string]interface{})
		
		// Logic based on filename
		baseName := filepath.Base(filePath)
		if strings.Contains(baseName, "kontur") {
			if h, ok := f.Properties["HEIGHT"]; ok {
				newProps["HEIGHT"] = h
			}
		} else if strings.Contains(baseName, "tanah") {
			if t, ok := f.Properties["MACAM_TANA"]; ok {
				newProps["MACAM_TANA"] = t
			}
		} else if strings.Contains(baseName, "jalan") {
			if n, ok := f.Properties["name"]; ok && n != nil {
				newProps["name"] = n
			}
			if t, ok := f.Properties["type"]; ok {
				newProps["type"] = t
			}
		} else if strings.Contains(baseName, "buildings") {
			// Keep nothing for buildings to minimize size
		} else {
			// Keep Name if exists (for admin boundaries etc)
			if n, ok := f.Properties["Name"]; ok {
				newProps["Name"] = n
			}
		}
		f.Properties = newProps

		// 2. Round Coordinates
		f.Geometry.Coordinates = roundCoordinates(f.Geometry.Coordinates)

		optimizedFeatures = append(optimizedFeatures, f)
	}
	fc.Features = optimizedFeatures

	// Write optimized file
	outPath := filepath.Join("data/optimized", filepath.Base(filePath))
	outData, err := json.Marshal(fc) // Minified (no Indent)
	if err != nil {
		fmt.Printf("Error marshaling JSON: %v\n", err)
		return
	}

	if err := ioutil.WriteFile(outPath, outData, 0644); err != nil {
		fmt.Printf("Error writing file: %v\n", err)
		return
	}

	fmt.Printf("Saved optimized file to %s\n", outPath)
}

func roundCoordinates(coords interface{}) interface{} {
	switch c := coords.(type) {
	case []interface{}:
		newCoords := make([]interface{}, len(c))
		for i, v := range c {
			newCoords[i] = roundCoordinates(v)
		}
		return newCoords
	case float64:
		return math.Round(c*100000) / 100000 // 5 decimal places (~1m precision)
	default:
		return c
	}
}
