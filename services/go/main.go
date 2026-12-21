package main

import (
	"bytes"
	"encoding/json"
	"io"
	"log"
	"net/http"
	"os"
	"strconv"
	"time"
)

const (
	maxDelayMs   = 60_000
	maxPayloadKb = 100 * 1024 // 100 МБ
)

var serviceName = getenv("SERVICE_NAME", "go")

func getenv(key, def string) string {
	if v := os.Getenv(key); v != "" {
		return v
	}
	return def
}

func writeBody(w http.ResponseWriter, contentType string, body []byte) {
	w.Header().Set("Content-Type", contentType)
	w.Header().Set("Content-Length", strconv.Itoa(len(body)))
	w.Write(body)
}

func writeJSON(w http.ResponseWriter, v any) {
	body, _ := json.Marshal(v)
	writeBody(w, "application/json", body)
}

func intParam(r *http.Request, name string, def, max int) (int, bool) {
	s := r.URL.Query().Get(name)
	if s == "" {
		return def, true
	}
	n, err := strconv.Atoi(s)
	if err != nil || n < 0 || n > max {
		return 0, false
	}
	return n, true
}

func fast(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, map[string]string{"service": serviceName, "status": "ok"})
}

func delay(w http.ResponseWriter, r *http.Request) {
	ms, ok := intParam(r, "ms", 100, maxDelayMs)
	if !ok {
		http.Error(w, "ms must be 0..60000", http.StatusBadRequest)
		return
	}
	time.Sleep(time.Duration(ms) * time.Millisecond)
	writeJSON(w, map[string]any{"service": serviceName, "delay_ms": ms})
}

func payload(w http.ResponseWriter, r *http.Request) {
	kb, ok := intParam(r, "kb", 1, maxPayloadKb)
	if !ok {
		http.Error(w, "kb must be 0..102400", http.StatusBadRequest)
		return
	}
	writeBody(w, "application/octet-stream", bytes.Repeat([]byte("x"), kb*1024))
}

func echo(w http.ResponseWriter, r *http.Request) {
	body, err := io.ReadAll(r.Body)
	if err != nil {
		http.Error(w, "cannot read body", http.StatusBadRequest)
		return
	}
	contentType := r.Header.Get("Content-Type")
	if contentType == "" {
		contentType = "application/octet-stream"
	}
	writeBody(w, contentType, body)
}

func health(w http.ResponseWriter, r *http.Request) {
	writeJSON(w, map[string]string{"status": "ok"})
}

func main() {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /fast", fast)
	mux.HandleFunc("GET /delay", delay)
	mux.HandleFunc("GET /payload", payload)
	mux.HandleFunc("POST /echo", echo)
	mux.HandleFunc("GET /health", health)

	srv := &http.Server{
		Addr:        ":" + getenv("PORT", "8000"),
		Handler:     mux,
		IdleTimeout: 5 * time.Second,
	}
	log.Printf("%s listening on %s", serviceName, srv.Addr)
	log.Fatal(srv.ListenAndServe())
}