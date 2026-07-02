//go:build diag
// +build diag

package main

import (
	"log"
	"net/http"
	"os"
	
	"github.com/gin-gonic/gin"
)

func main() {
	// Create a simple log file
	f, err := os.OpenFile("diag.log", os.O_RDWR|os.O_CREATE|os.O_APPEND, 0666)
	if err != nil {
		log.Fatalf("error opening file: %v", err)
	}
	defer f.Close()
	log.SetOutput(f)

	log.Println("Diagnostic App Starting...")

	// Print Environment
	log.Println("--- Environment ---")
	for _, e := range os.Environ() {
		log.Println(e)
	}

	// Try to bind port
	port := os.Getenv("PORT")
	if port == "" {
		port = "3012" // Match the main app port
	}
	log.Printf("Attempting to bind port %s", port)

	r := gin.Default()
	r.GET("/", func(c *gin.Context) {
		c.String(http.StatusOK, "Diagnostic App Works!")
	})

	err = r.Run(":" + port)
	if err != nil {
		log.Fatalf("Failed to run server: %v", err)
	}
}
