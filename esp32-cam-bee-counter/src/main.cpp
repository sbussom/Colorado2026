/**
 * ESP32-CAM Bee Counter (vehicle / RV)
 *
 * - Snaps JPEG photos on an interval
 * - Counts bee-sized moving blobs via frame differencing
 * - Serves a phone-friendly web UI over WiFi / SoftAP
 *
 * Board: AI Thinker ESP32-CAM (OV2640)
 * Flash with PlatformIO:  pio run -t upload
 * Serial monitor:         pio device monitor
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_camera.h>
#include <img_converters.h>
#include <ArduinoJson.h>
#include "config.h"

#if USE_SD_CARD
#include <SD_MMC.h>
#include <FS.h>
#endif

// ---------- AI Thinker ESP32-CAM pin map ----------
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

WebServer server(80);

// Latest JPEG kept in PSRAM for /capture
uint8_t *latestJpeg = nullptr;
size_t   latestJpegLen = 0;
SemaphoreHandle_t jpegMutex;

// Analysis resolution (QQVGA)
static const int FW = 160;
static const int FH = 120;
uint8_t *prevGray = nullptr;
uint8_t *currGray = nullptr;
bool hasPrevFrame = false;

// Counters
volatile uint32_t totalBeeEvents = 0;
volatile uint32_t lastFrameBees  = 0;
volatile uint32_t captureCount   = 0;
volatile uint32_t falseRejects   = 0;
unsigned long lastCaptureMs = 0;
String lastStatus = "booting";
String ipAddress  = "";

static const int HISTORY_LEN = 60;
uint8_t beeHistory[HISTORY_LEN] = {0};
int historyIndex = 0;

// Scratch queue for blob flood-fill (BSS, not stack)
static int qx[FW * FH / 2];
static int qy[FW * FH / 2];
static uint8_t *motionMask = nullptr;

bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  // Stay in RGB565 so we can analyze + JPEG-encode without mode switching
  config.pixel_format = PIXFORMAT_RGB565;
  config.frame_size   = FRAMESIZE_QVGA;  // 320x240
  config.grab_mode    = CAMERA_GRAB_LATEST;
  config.fb_location  = CAMERA_FB_IN_PSRAM;
  config.jpeg_quality = 12;
  config.fb_count     = psramFound() ? 2 : 1;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed: 0x%x\n", err);
    return false;
  }

  sensor_t *s = esp_camera_sensor_get();
  if (s) {
    s->set_brightness(s, 0);
    s->set_contrast(s, 1);
    s->set_saturation(s, 0);
    s->set_whitebal(s, 1);
    s->set_gain_ctrl(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_hmirror(s, 0);
    s->set_vflip(s, 0);
  }
  return true;
}

void setFlash(bool on) {
#if USE_FLASH_LED
  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, on ? HIGH : LOW);
#else
  (void)on;
#endif
}

static inline uint16_t readRgb565(const uint8_t *buf, int index) {
  // ESP32 camera RGB565 is typically big-endian in the framebuffer
  return ((uint16_t)buf[index * 2] << 8) | buf[index * 2 + 1];
}

static inline uint8_t luminance(uint16_t p) {
  uint8_t r = ((p >> 11) & 0x1F) << 3;
  uint8_t g = ((p >> 5) & 0x3F) << 2;
  uint8_t b = (p & 0x1F) << 3;
  return (uint8_t)((r * 30 + g * 59 + b * 11) / 100);
}

void frameToGray(const camera_fb_t *fb, uint8_t *outGray) {
  const int w = fb->width;
  const int h = fb->height;
  for (int y = 0; y < FH; y++) {
    for (int x = 0; x < FW; x++) {
      int sx = (x * w) / FW;
      int sy = (y * h) / FH;
      uint16_t p = readRgb565(fb->buf, sy * w + sx);
      outGray[y * FW + x] = luminance(p);
    }
  }
}

uint16_t countBeeBlobs(const uint8_t *prev, const uint8_t *curr) {
  if (!motionMask) return 0;

  for (int y = 0; y < FH; y++) {
    for (int x = 0; x < FW; x++) {
      int i = y * FW + x;
      if (x < ROI_MARGIN_PX || x >= FW - ROI_MARGIN_PX ||
          y < ROI_MARGIN_PX || y >= FH - ROI_MARGIN_PX) {
        motionMask[i] = 0;
        continue;
      }
      int d = abs((int)curr[i] - (int)prev[i]);
      motionMask[i] = (d >= MOTION_THRESHOLD) ? 1 : 0;
    }
  }

  uint16_t bees = 0;
  const int qMax = FW * FH / 2;

  for (int y = ROI_MARGIN_PX; y < FH - ROI_MARGIN_PX; y++) {
    for (int x = ROI_MARGIN_PX; x < FW - ROI_MARGIN_PX; x++) {
      int start = y * FW + x;
      if (!motionMask[start]) continue;

      int qh = 0, qt = 0;
      qx[qt] = x;
      qy[qt] = y;
      qt++;
      motionMask[start] = 0;

      int area = 0;
      int minx = x, maxx = x, miny = y, maxy = y;

      while (qh < qt && qt < qMax - 4) {
        int cx = qx[qh];
        int cy = qy[qh];
        qh++;
        area++;
        if (cx < minx) minx = cx;
        if (cx > maxx) maxx = cx;
        if (cy < miny) miny = cy;
        if (cy > maxy) maxy = cy;

        const int nxy[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int k = 0; k < 4; k++) {
          int nx = cx + nxy[k][0];
          int ny = cy + nxy[k][1];
          if (nx < ROI_MARGIN_PX || nx >= FW - ROI_MARGIN_PX ||
              ny < ROI_MARGIN_PX || ny >= FH - ROI_MARGIN_PX) continue;
          int ni = ny * FW + nx;
          if (motionMask[ni]) {
            motionMask[ni] = 0;
            qx[qt] = nx;
            qy[qt] = ny;
            qt++;
          }
        }
      }

      int bw = maxx - minx + 1;
      int bh = maxy - miny + 1;
      bool compact = (bw > 0 && bh > 0 &&
                      (float)area / (float)(bw * bh) > 0.25f &&
                      bw <= 40 && bh <= 40);

      if (area >= MIN_BEE_PIXELS && area <= MAX_BEE_PIXELS && compact) {
        bees++;
      } else if (area > 0) {
        falseRejects++;
      }
    }
  }
  return bees;
}

bool storeJpegFromRgb565(camera_fb_t *fb) {
  uint8_t *jpg = nullptr;
  size_t jpgLen = 0;
  bool ok = fmt2jpg(fb->buf, fb->len, fb->width, fb->height,
                    PIXFORMAT_RGB565, 80, &jpg, &jpgLen);
  if (!ok || !jpg) {
    lastStatus = "jpeg encode failed";
    return false;
  }

  if (xSemaphoreTake(jpegMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
    if (latestJpeg) {
      free(latestJpeg);
      latestJpeg = nullptr;
      latestJpegLen = 0;
    }
    latestJpeg = jpg;
    latestJpegLen = jpgLen;
    xSemaphoreGive(jpegMutex);
  } else {
    free(jpg);
    return false;
  }

#if USE_SD_CARD
  if (SD_MMC.cardType() != CARD_NONE) {
    char path[48];
    snprintf(path, sizeof(path), "/bee_%lu.jpg", (unsigned long)captureCount);
    File f = SD_MMC.open(path, FILE_WRITE);
    if (f) {
      if (xSemaphoreTake(jpegMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        f.write(latestJpeg, latestJpegLen);
        xSemaphoreGive(jpegMutex);
      }
      f.close();
    }
  }
#endif
  return true;
}

void runCaptureCycle() {
  if (!currGray || !prevGray) {
    lastStatus = "no gray buffers";
    return;
  }

  setFlash(true);
  delay(20);
  camera_fb_t *fb = esp_camera_fb_get();
  setFlash(false);

  if (!fb) {
    lastStatus = "capture failed";
    return;
  }
  if (fb->format != PIXFORMAT_RGB565) {
    lastStatus = "bad pixel format";
    esp_camera_fb_return(fb);
    return;
  }

  frameToGray(fb, currGray);

  uint16_t bees = 0;
  if (hasPrevFrame) {
    bees = countBeeBlobs(prevGray, currGray);
  }
  memcpy(prevGray, currGray, FW * FH);
  hasPrevFrame = true;

  lastFrameBees = bees;
  totalBeeEvents += bees;
  beeHistory[historyIndex] = (uint8_t)min<uint16_t>(bees, 255);
  historyIndex = (historyIndex + 1) % HISTORY_LEN;

  bool jpgOk = storeJpegFromRgb565(fb);
  esp_camera_fb_return(fb);

  if (!jpgOk) return;

  captureCount++;
  lastStatus = "ok";
  Serial.printf("[bee] frame=%u bees=%u total=%u jpeg=%u bytes\n",
                (unsigned)captureCount, (unsigned)bees,
                (unsigned)totalBeeEvents, (unsigned)latestJpegLen);
}

void connectWifi() {
  WiFi.mode(WIFI_AP_STA);

  if (strlen(WIFI_SSID) > 0 && String(WIFI_SSID) != "YOUR_RV_WIFI") {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    Serial.printf("Connecting to %s", WIFI_SSID);
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 12000) {
      delay(400);
      Serial.print(".");
    }
    Serial.println();
    if (WiFi.status() == WL_CONNECTED) {
      ipAddress = WiFi.localIP().toString();
      Serial.printf("STA IP: %s\n", ipAddress.c_str());
    } else {
      Serial.println("STA failed — SoftAP still available");
    }
  } else {
    Serial.println("STA not configured — SoftAP only");
  }

  bool ap = WiFi.softAP(AP_SSID, AP_PASSWORD, AP_CHANNEL);
  Serial.printf("SoftAP %s (%s) IP %s\n",
                ap ? "up" : "FAILED", AP_SSID,
                WiFi.softAPIP().toString().c_str());
  if (ipAddress.length() == 0) {
    ipAddress = WiFi.softAPIP().toString();
  }
}

const char INDEX_HTML[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1"/>
<title>RV Bee Counter</title>
<style>
  :root { --bg:#0f1410; --card:#1a241c; --accent:#f5c542; --text:#e8f0e9; --muted:#8aa08c; }
  *{box-sizing:border-box}
  body{margin:0;font-family:system-ui,sans-serif;background:var(--bg);color:var(--text)}
  header{padding:16px 18px;background:#142018;border-bottom:1px solid #2a3a2c;
    display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap}
  h1{font-size:1.15rem;margin:0}
  .badge{background:var(--accent);color:#1a1400;padding:4px 10px;border-radius:999px;font-weight:700;font-size:.8rem}
  main{padding:14px;display:grid;gap:14px;max-width:720px;margin:0 auto}
  .card{background:var(--card);border:1px solid #2a3a2c;border-radius:14px;padding:14px}
  .grid{display:grid;grid-template-columns:repeat(3,1fr);gap:10px}
  .stat{text-align:center}
  .stat .n{font-size:1.7rem;font-weight:800;color:var(--accent)}
  .stat .l{font-size:.75rem;color:var(--muted);margin-top:2px}
  img#shot{width:100%;border-radius:10px;background:#000;aspect-ratio:4/3;object-fit:contain}
  button,a.btn{appearance:none;border:0;border-radius:10px;padding:12px 14px;font-weight:700;
    background:var(--accent);color:#1a1400;text-decoration:none;display:inline-block;cursor:pointer}
  .row{display:flex;gap:8px;flex-wrap:wrap}
  canvas{width:100%;height:80px;background:#101610;border-radius:8px}
  .muted{color:var(--muted);font-size:.85rem}
  footer{padding:8px 18px 24px;text-align:center;color:var(--muted);font-size:.75rem}
</style>
</head>
<body>
<header>
  <h1>🐝 <span id="name">Bee Counter</span></h1>
  <span class="badge" id="status">...</span>
</header>
<main>
  <div class="card grid">
    <div class="stat"><div class="n" id="last">0</div><div class="l">This frame</div></div>
    <div class="stat"><div class="n" id="total">0</div><div class="l">Total events</div></div>
    <div class="stat"><div class="n" id="snaps">0</div><div class="l">Photos</div></div>
  </div>
  <div class="card">
    <div class="row" style="justify-content:space-between;align-items:center;margin-bottom:8px">
      <strong>Latest snap</strong>
      <span class="muted" id="ip"></span>
    </div>
    <img id="shot" alt="latest capture" src="/capture?ts=0"/>
    <div class="row" style="margin-top:10px">
      <button onclick="snap()">Snap now</button>
      <button onclick="resetCounts()" style="background:#3d4f40;color:var(--text)">Reset counts</button>
      <a class="btn" href="/capture" download="bee.jpg" style="background:#3d4f40;color:var(--text)">Download</a>
    </div>
  </div>
  <div class="card">
    <strong>Activity (last samples)</strong>
    <canvas id="chart" width="600" height="80"></canvas>
    <p class="muted" id="hint">Mount the cam near a hive entrance or flowers (~30–60 cm). If the RV vibration false-triggers counts, raise MOTION_THRESHOLD in config.h.</p>
  </div>
</main>
<footer>ESP32-CAM · vehicle bee counter</footer>
<script>
async function refresh(){
  try{
    const r = await fetch('/api/status');
    const j = await r.json();
    document.getElementById('name').textContent = j.name || 'Bee Counter';
    document.getElementById('last').textContent = j.last_bees;
    document.getElementById('total').textContent = j.total_bees;
    document.getElementById('snaps').textContent = j.captures;
    document.getElementById('status').textContent = j.status;
    document.getElementById('ip').textContent = j.ip;
    document.getElementById('shot').src = '/capture?ts=' + Date.now();
    draw(j.history || []);
  }catch(e){ document.getElementById('status').textContent = 'offline'; }
}
function draw(hist){
  const c = document.getElementById('chart');
  const ctx = c.getContext('2d');
  ctx.clearRect(0,0,c.width,c.height);
  const max = Math.max(1, ...hist);
  ctx.strokeStyle = '#f5c542';
  ctx.lineWidth = 2;
  ctx.beginPath();
  hist.forEach((v,i)=>{
    const x = (i/(hist.length-1||1))*(c.width-4)+2;
    const y = c.height - 4 - (v/max)*(c.height-10);
    i?ctx.lineTo(x,y):ctx.moveTo(x,y);
  });
  ctx.stroke();
}
async function snap(){ await fetch('/api/snap',{method:'POST'}); refresh(); }
async function resetCounts(){ await fetch('/api/reset',{method:'POST'}); refresh(); }
refresh(); setInterval(refresh, 3000);
</script>
</body>
</html>
)HTML";

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleCapture() {
  if (xSemaphoreTake(jpegMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
    server.send(503, "text/plain", "Busy");
    return;
  }
  if (!latestJpeg || latestJpegLen == 0) {
    xSemaphoreGive(jpegMutex);
    server.send(503, "text/plain", "No image yet");
    return;
  }

  // Duplicate buffer so we can release the mutex before writing to the client
  size_t len = latestJpegLen;
  uint8_t *copy = (uint8_t *)ps_malloc(len);
  if (!copy) {
    xSemaphoreGive(jpegMutex);
    server.send(500, "text/plain", "OOM");
    return;
  }
  memcpy(copy, latestJpeg, len);
  xSemaphoreGive(jpegMutex);

  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(len);
  server.send(200, "image/jpeg", "");
  server.client().write(copy, len);
  free(copy);
}

void handleStatus() {
  JsonDocument doc;
  doc["name"] = DEVICE_NAME;
  doc["last_bees"] = (uint32_t)lastFrameBees;
  doc["total_bees"] = (uint32_t)totalBeeEvents;
  doc["captures"] = (uint32_t)captureCount;
  doc["false_rejects"] = (uint32_t)falseRejects;
  doc["status"] = lastStatus;
  doc["ip"] = ipAddress;
  doc["rssi"] = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
  doc["free_heap"] = ESP.getFreeHeap();
  doc["psram"] = ESP.getFreePsram();
  JsonArray hist = doc["history"].to<JsonArray>();
  for (int i = 0; i < HISTORY_LEN; i++) {
    int idx = (historyIndex + i) % HISTORY_LEN;
    hist.add(beeHistory[idx]);
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleSnap() {
  runCaptureCycle();
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleReset() {
  totalBeeEvents = 0;
  lastFrameBees = 0;
  falseRejects = 0;
  memset(beeHistory, 0, sizeof(beeHistory));
  server.send(200, "application/json", "{\"ok\":true}");
}

void setupWeb() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/capture", HTTP_GET, handleCapture);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/snap", HTTP_POST, handleSnap);
  server.on("/api/snap", HTTP_GET, handleSnap);
  server.on("/api/reset", HTTP_POST, handleReset);
  server.on("/api/reset", HTTP_GET, handleReset);
  server.begin();
  Serial.println("HTTP server on :80");
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== ESP32-CAM Bee Counter (vehicle) ===");

  jpegMutex = xSemaphoreCreateMutex();

  if (!psramFound()) {
    Serial.println("WARNING: PSRAM not found — use a real ESP32-CAM module");
  }

  prevGray = (uint8_t *)ps_malloc(FW * FH);
  currGray = (uint8_t *)ps_malloc(FW * FH);
  motionMask = (uint8_t *)ps_malloc(FW * FH);
  if (!prevGray || !currGray || !motionMask) {
    Serial.println("Failed to alloc analysis buffers");
  }

#if USE_SD_CARD
  if (!SD_MMC.begin()) {
    Serial.println("SD card mount failed (continuing without SD)");
  } else {
    Serial.println("SD card ready");
  }
#endif

  if (!initCamera()) {
    lastStatus = "camera fail";
  } else {
    lastStatus = "camera ok";
  }

  connectWifi();
  setupWeb();

  delay(500);
  runCaptureCycle();
  lastCaptureMs = millis();
}

void loop() {
  server.handleClient();

  unsigned long now = millis();
  if (now - lastCaptureMs >= CAPTURE_INTERVAL_MS) {
    lastCaptureMs = now;
    runCaptureCycle();
  }
}
