# 🎮 ESP32-C3 3 EXTERNAL BUTTON ESP-NOW REMOTE CONTROLLER

Sub-millisecond latency **ESP-NOW 2.4GHz wireless remote controller** with **3 physical external pushbuttons** connected to GPIO 1, GPIO 2, and GPIO 3.

---

## 🔌 3 External Pushbutton Wiring Diagram (ESP32-C3 Kumanda Şeması)

Connect 3 tactile pushbuttons between the specified GPIO pins and **GND**:

| Physical Component | ESP32-C3 Pin | Wiring Connection | Function / İşlev |
|---|---|---|---|
| **Harici Buton 1** | **GPIO 1** | GPIO 1 ➔ Buton ➔ **GND** | **Mod / Sayfa Değiştirme**: Astroid Star 3D <-> Telemetry Info |
| **Harici Buton 2** | **GPIO 2** | GPIO 2 ➔ Buton ➔ **GND** | **Ekran Parlaklık Ayarı**: Kademeli parlaklık (%100 -> %50 -> %25) |
| **Harici Buton 3** | **GPIO 3** | GPIO 3 ➔ Buton ➔ **GND** | **Dönme Hızı Ayarı**: 3D animasyon dönme hızı (1.0x -> 2.0x -> 0.5x) |
| **Dahili RGB LED** | **GPIO 8** | Internal Onboard WS2812 | **Durum Göstergesi**: Sarı = Başlatılıyor, Yeşil = Hazır, Mavi Flaş = Komut İletildi |
| **5V / VCC** | USB / Power | 5V Güç Beslemesi | Güç girişi |
| **GND** | Ground | Ortak Toprak Hattı | Tüm butonların ortak bacağı |

> **İç Dirençler (Internal Pull-Up)**: Kod içerisinde `INPUT_PULLUP` aktif edildiği için harici direnç takmanıza gerek yoktur! Butonların bir bacağını ilgili GPIO pinine, diğer bacağını **GND** pinine bağlamanız yeterlidir.

---

## 🚀 Upload Command (ESP32-C3 Yükleme Komutu)

```bash
echo 1579 | sudo -S chmod 666 /dev/ttyACM0
/tmp/pio_env/bin/pio run -d /home/kaan/Desktop/dash/c3_remote --target upload
```
