# Wireless ESP-NOW Control Unit

A two-board system: an **ESP32-C3** button remote drives an **ESP32-S3** display unit over **ESP-NOW** with under 2 ms latency.

- `c3_remote/` — remote firmware (buttons → ESP-NOW packets)
- `src/` — display unit firmware (LovyanGFX, 480×320 TFT, SPI DMA + PSRAM double buffer, real-time 3D visualiser, clock)
- `ytm_companion.py`, `ytm_usb_companion.py` — PC companions that push now-playing info over Wi-Fi or USB

Before flashing, set `wifiSSID` / `wifiPass` in both `main.cpp` files, the display's MAC (`s3_mac_address`) in the remote and the remote's MAC (`allowedRemoteMac`) in the display, so only your remote can control it. ESP-NOW traffic here is not encrypted.
Install companion dependencies with `pip install -r requirements.txt`. For the companions set `ESP32_IP` or `ESP32_S3_MAC` as environment variables.
