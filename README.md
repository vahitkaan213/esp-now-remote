# Wireless ESP-NOW Control Unit

A two-board system: an **ESP32-C3** button remote drives an **ESP32-S3** display unit over **ESP-NOW**
(direct 2.4 GHz peer-to-peer, no router in the path) with **under 2 ms** latency.

## Display unit — `src/`

- ESP32-S3 (16 MB flash, 8 MB PSRAM) with a 480×320 TFT driven by **LovyanGFX** over SPI with DMA.
- **PSRAM double buffer**, so full frames are drawn off-screen and pushed without tearing.
- Pages: a **real-time 3D visualiser** and a segment-style clock with colour themes.
- Accepts commands only from the paired remote's MAC address.

## Remote — `c3_remote/`

ESP32-C3 with three push buttons:

| Button | Action |
|---|---|
| 1 | Switch page |
| 2 | Cycle screen brightness (low / mid / high) |
| 3 | Cycle the clock colour theme |

Each press is sent as a small ESP-NOW packet with a 120 ms debounce on the receiver.

## PC companions

`ytm_companion.py` (Wi-Fi) and `ytm_usb_companion.py` (USB serial) read the PC's now-playing info with `playerctl`
and send it to the display. They belong to an **earlier firmware version** with a now-playing page; the current
firmware in `src/` does not receive this data yet. Install with `pip install -r requirements.txt`.

## Setup

Before flashing, set `wifiSSID` / `wifiPass` in both `main.cpp` files, the display's MAC (`s3_mac_address`) in the
remote and the remote's MAC (`allowedRemoteMac`) in the display. ESP-NOW traffic here is not encrypted.
Build both with PlatformIO.
