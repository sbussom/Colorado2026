# ESP32-CAM Bee Counter (Vehicle / RV)

Count bees and snap photos with an **AI Thinker ESP32-CAM**. Built for outdoor / RV use on your Colorado trip — mount it near a hive entrance, flowers, or a feeder, then open the phone UI.

## What it does

- Snaps a photo every few seconds (default **3 s**)
- Counts **bee-sized moving blobs** (motion + size filter)
- Serves a **phone-friendly web UI** with:
  - latest photo
  - bees in this frame
  - total bee events
  - activity chart
  - Snap now / Reset / Download

> This is an on-device motion/blob counter, not a neural network. It works best at a fixed distance with bees flying across a relatively stable background. Tune thresholds if the RV vibrates.

## Hardware

| Item | Notes |
|------|--------|
| ESP32-CAM (AI Thinker, OV2640) | Required (needs PSRAM) |
| USB‑TTL adapter (3.3 V) | FTDI / CP2102 for flashing |
| 5 V power | USB power bank or RV USB — **≥ 1 A** recommended |
| Optional microSD | Set `USE_SD_CARD 1` to save JPEGs |

### Wiring for flash (AI Thinker)

| ESP32-CAM | USB‑TTL |
|-----------|---------|
| 5V | 5V |
| GND | GND |
| U0R | TX |
| U0T | RX |
| IO0 → GND | (hold GPIO0 to GND while resetting to enter flash mode) |

After upload, **remove IO0–GND**, press RESET, then open the serial monitor / WiFi UI.

### Mounting on the vehicle

- Aim at hive entrance or flowers, about **30–60 cm** away
- Secure firmly (vibration = false motion)
- Shade the lens from direct sun glare when possible
- Power from a USB pack or always-on RV USB

## Setup

1. Install [PlatformIO](https://platformio.org/) (VS Code / Cursor extension or CLI).
2. Edit WiFi in [`include/config.h`](include/config.h):

```cpp
#define WIFI_SSID     "YOUR_RV_WIFI"
#define WIFI_PASSWORD "YOUR_PASSWORD"
```

If you leave the defaults, the cam still starts a SoftAP:

- SSID: `BeeCounter-CAM`
- Password: `beecount1`
- Open: `http://192.168.4.1`

3. Build & flash:

```bash
cd esp32-cam-bee-counter
pio run -t upload
pio device monitor
```

4. On your phone, join the RV WiFi (or the SoftAP) and open the printed IP from serial, e.g. `http://192.168.4.1`.

## Tuning bee detection

In `include/config.h`:

| Setting | Effect |
|---------|--------|
| `CAPTURE_INTERVAL_MS` | How often to snap + count |
| `MOTION_THRESHOLD` | Raise if vibration / wind grass false-triggers |
| `MIN_BEE_PIXELS` / `MAX_BEE_PIXELS` | Blob size window (distance dependent) |
| `ROI_MARGIN_PX` | Ignore frame edges |
| `USE_FLASH_LED` | Night helper (usually off outdoors) |

## API

| Method | Path | Description |
|--------|------|-------------|
| GET | `/` | Web UI |
| GET | `/capture` | Latest JPEG |
| GET | `/api/status` | JSON counts + history |
| POST/GET | `/api/snap` | Force a capture cycle |
| POST/GET | `/api/reset` | Zero counters |

## Project layout

```
esp32-cam-bee-counter/
├── platformio.ini
├── include/config.h
├── src/main.cpp
└── README.md
```

## Limits / next upgrades

- Counts **motion events that look bee-sized**, not species ID
- No crossing line / in-vs-out direction yet
- Possible upgrades: Edge Impulse model, SD logging + timestamps, GPS tag, solar + deep sleep

## Safety note

Keep the cam and wiring weather-protected. Don’t power the ESP32-CAM from 12 V RV batteries without a proper 5 V regulator.
