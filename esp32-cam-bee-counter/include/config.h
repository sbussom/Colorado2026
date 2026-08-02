#pragma once

// ============ WiFi (RV / phone hotspot) ============
// Leave STA empty to boot as Access Point only.
#ifndef WIFI_SSID
#define WIFI_SSID     "YOUR_RV_WIFI"
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "YOUR_PASSWORD"
#endif

// SoftAP fallback so you can always connect from a phone
#define AP_SSID       "BeeCounter-CAM"
#define AP_PASSWORD   "beecount1"   // min 8 chars
#define AP_CHANNEL    1

// ============ Capture / counting ============
// How often to snap a JPEG + run bee detection (ms)
#define CAPTURE_INTERVAL_MS   3000

// Motion threshold (0-255). Lower = more sensitive.
#define MOTION_THRESHOLD      28

// Blob size filter in pixels (tune for camera distance)
#define MIN_BEE_PIXELS        8
#define MAX_BEE_PIXELS        400

// Ignore edges (reduces false triggers from vibration on a vehicle)
#define ROI_MARGIN_PX         12

// Flash LED (AI Thinker ESP32-CAM = GPIO 4). Keep off outdoors in daylight.
#define USE_FLASH_LED         0
#define FLASH_LED_PIN         4

// Optional: save JPEGs to SD card (requires SD wired / onboard slot)
#define USE_SD_CARD           0

// Device label shown in UI (useful if you run several units)
#define DEVICE_NAME           "RV Bee Counter"
