#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <Adafruit_NeoPixel.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <WebServer.h>
#include <time.h>
#include <math.h>

// --- HARDWARE CONFIGURATION FOR ESP32-S3 N16R8 ---
#define PIN_SCLK    12
#define PIN_MOSI    11
#define PIN_MISO    13
#define PIN_CS      10
#define PIN_DC       9
#define PIN_RST     46
#define PIN_BL       3
#define PIN_BOOT     0
#define PIN_NEOPIXEL 48

// --- STRICT SINGLE WI-FI CREDENTIALS FOR NTP TIME SYNC ---
const char* wifiSSID = "YOUR_WIFI_SSID";
const char* wifiPass = "YOUR_WIFI_PASSWORD";

WebServer server(80);

// --- ESP-NOW COMMAND STRUCTURE ---
typedef struct struct_message {
    uint8_t cmdType; // 1 = Toggle Page, 2 = Set Brightness, 3 = Toggle Clock Color
    uint8_t value;   // Parameter value
} struct_message;

struct_message incomingCommand;

// --- LOVYANGFX DISPLAY CLASS ---
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9488 _panel_instance;
  lgfx::Bus_SPI       _bus_instance;
  lgfx::Light_PWM     _light_instance;

public:
  LGFX() {
    {
      auto cfg = _bus_instance.config();
      cfg.spi_host     = SPI2_HOST;
      cfg.spi_mode     = 0;
      cfg.freq_write   = 40000000; // 40MHz Stable SPI DMA
      cfg.freq_read    = 16000000;
      cfg.spi_3wire    = false;
      cfg.use_lock     = true;
      cfg.dma_channel  = SPI_DMA_CH_AUTO;
      cfg.pin_sclk     = PIN_SCLK;
      cfg.pin_mosi     = PIN_MOSI;
      cfg.pin_miso     = PIN_MISO;
      cfg.pin_dc       = PIN_DC;
      _bus_instance.config(cfg);
      _panel_instance.setBus(&_bus_instance);
    }
    {
      auto cfg = _panel_instance.config();
      cfg.pin_cs           = PIN_CS;
      cfg.pin_rst          = PIN_RST;
      cfg.pin_busy         = -1;
      cfg.panel_width      = 320;
      cfg.panel_height     = 480;
      cfg.offset_x         = 0;
      cfg.offset_y         = 0;
      cfg.offset_rotation  = 0;
      cfg.dummy_read_pixel = 8;
      cfg.dummy_read_bits  = 1;
      cfg.readable         = true;
      cfg.invert           = false;
      cfg.rgb_order        = false;
      cfg.dlen_16bit       = false;
      cfg.bus_shared       = true;
      _panel_instance.config(cfg);
    }
    {
      auto cfg = _light_instance.config();
      cfg.pin_bl      = PIN_BL;
      cfg.invert      = false;
      cfg.freq        = 44100;
      cfg.pwm_channel = 7;
      _light_instance.config(cfg);
      _panel_instance.setLight(&_light_instance);
    }
    setPanel(&_panel_instance);
  }
};

LGFX lcd;
LGFX_Sprite spr(&lcd);
Adafruit_NeoPixel pixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

#define NUM_PAGES 2
volatile uint8_t currentPage = 1; // Page 0: Info HUD, Page 1: Pure Digital Clock
uint8_t lastRenderedPage = 255;   // Tracks page transitions

// DEFAULT DIM BRIGHTNESS (40) ON BOOT!
uint8_t screenBrightness = 40;

// DEFAULT RED COLOR PALETTE (Index 0 = TFT_RED) ON BOOT!
uint16_t clockColorPalette[] = {TFT_RED, TFT_GREEN, TFT_CYAN, TFT_MAGENTA, TFT_YELLOW, TFT_WHITE, TFT_ORANGE};
#define NUM_CLOCK_COLORS 7
volatile uint8_t clockColorIdx = 0; // Starts RED!

// Performance Telemetry Variables
float currentFPS = 60.0f;
uint32_t lastFrameTimeUs = 0;
float frameRenderTimeMs = 16.6f;

// Clock Cache & Ticking Variables
int cachedHour = 10;
int cachedMin = 35;
bool ntpSyncedOnce = false;
uint32_t lastNtpSyncAttempt = 0;

// Soft LED Colors for Pages (Red Accent for Dim Clock Page)
uint8_t neoColors[NUM_PAGES][3] = {
  {0, 255, 128}, // Soft Emerald Green (Page 0 Info HUD)
  {255, 0, 0}    // Soft Red (Page 1 Dim Red Clock)
};

void setSoftLedColor(uint8_t page) {
  uint8_t r = neoColors[page][0] / 10;
  uint8_t g = neoColors[page][1] / 10;
  uint8_t b = neoColors[page][2] / 10;
  pixel.setPixelColor(0, pixel.Color(r, g, b));
  pixel.show();
}

// ESP-NOW Data Received Callback Handler (Handles ALL 3 Remote Buttons!)
// Only the paired remote may control the display. ESP-NOW is unencrypted here, so this is a
// basic filter against other nearby ESP-NOW devices, not authentication. Set to the remote's MAC.
const uint8_t allowedRemoteMac[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

void OnEspNowDataRecv(const uint8_t * mac, const uint8_t *incomingData, int len) {
  static uint32_t lastRecvTime = 0;
  static const uint8_t unset[6] = {0};
  if (memcmp(allowedRemoteMac, unset, 6) != 0 && memcmp(mac, allowedRemoteMac, 6) != 0) return;
  if (len == sizeof(struct_message)) {
    memcpy(&incomingCommand, incomingData, sizeof(incomingCommand));

    if (millis() - lastRecvTime > 120) { // 120ms debounce window
      lastRecvTime = millis();

      if (incomingCommand.cmdType == 1) {
        // Button 1 (GPIO 4): Toggle Screen Page
        currentPage = (currentPage + 1) % NUM_PAGES;
        Serial.printf("⚡ ESP-NOW Button 1: Page Toggled to %d\n", currentPage);
      } else if (incomingCommand.cmdType == 2) {
        // Button 2 (GPIO 5): Cycle Brightness (40 Dim -> 120 Mid -> 240 High)
        static uint8_t bCycle = 0;
        bCycle = (bCycle + 1) % 3;
        screenBrightness = (bCycle == 0) ? 40 : ((bCycle == 1) ? 120 : 240);
        lcd.setBrightness(screenBrightness);
        Serial.printf("⚡ ESP-NOW Button 2: Screen Brightness set to %d\n", screenBrightness);
      } else if (incomingCommand.cmdType == 3) {
        // Button 3 (GPIO 6): Toggle Digital Segment Clock Color Theme!
        clockColorIdx = (clockColorIdx + 1) % NUM_CLOCK_COLORS;
        Serial.printf("⚡ ESP-NOW Button 3: Clock Color set to index %d\n", clockColorIdx);
      }
    }
  }
}

// Draw EXTRA BOLD Vector Digital Segment Digit
void drawDigitalSegmentDigit(int x, int y, int w, int h, int digit, uint16_t color) {
  int t = 22; // Extra BOLD line thickness!
  bool seg[7];

  switch (digit) {
    case 0: seg[0]=1; seg[1]=1; seg[2]=1; seg[3]=1; seg[4]=1; seg[5]=1; seg[6]=0; break;
    case 1: seg[0]=0; seg[1]=1; seg[2]=1; seg[3]=0; seg[4]=0; seg[5]=0; seg[6]=0; break;
    case 2: seg[0]=1; seg[1]=1; seg[2]=0; seg[3]=1; seg[4]=1; seg[5]=0; seg[6]=1; break;
    case 3: seg[0]=1; seg[1]=1; seg[2]=1; seg[3]=1; seg[4]=0; seg[5]=0; seg[6]=1; break;
    case 4: seg[0]=0; seg[1]=1; seg[2]=1; seg[3]=0; seg[4]=0; seg[5]=1; seg[6]=1; break;
    case 5: seg[0]=1; seg[1]=0; seg[2]=1; seg[3]=1; seg[4]=0; seg[5]=1; seg[6]=1; break;
    case 6: seg[0]=1; seg[1]=0; seg[2]=1; seg[3]=1; seg[4]=1; seg[5]=1; seg[6]=1; break;
    case 7: seg[0]=1; seg[1]=1; seg[2]=1; seg[3]=0; seg[4]=0; seg[5]=0; seg[6]=0; break;
    case 8: seg[0]=1; seg[1]=1; seg[2]=1; seg[3]=1; seg[4]=1; seg[5]=1; seg[6]=1; break;
    case 9: seg[0]=1; seg[1]=1; seg[2]=1; seg[3]=1; seg[4]=0; seg[5]=1; seg[6]=1; break;
    default: for(int i=0;i<7;i++) seg[i]=0; break;
  }

  int hHalf = h / 2;

  if (seg[0]) spr.fillRect(x + t/2, y, w - t, t, color);
  if (seg[1]) spr.fillRect(x + w - t, y + t/2, t, hHalf - t/2, color);
  if (seg[2]) spr.fillRect(x + w - t, y + hHalf, t, hHalf - t/2, color);
  if (seg[3]) spr.fillRect(x + t/2, y + h - t, w - t, t, color);
  if (seg[4]) spr.fillRect(x, y + hHalf, t, hHalf - t/2, color);
  if (seg[5]) spr.fillRect(x, y + t/2, t, hHalf - t/2, color);
  if (seg[6]) spr.fillRect(x + t/2, y + hHalf - t/2, w - t, t, color);
}

// High Precision Real-Time POSIX & Wi-Fi NTP Time Sync
void updateCachedTime() {
  time_t now;
  time(&now);
  struct tm timeinfo;
  localtime_r(&now, &timeinfo);

  if (timeinfo.tm_year > 120) {
    cachedHour = timeinfo.tm_hour;
    cachedMin = timeinfo.tm_min;
    ntpSyncedOnce = true;
  }

  // Periodic NTP Sync when connected to Wi-Fi
  if (WiFi.status() == WL_CONNECTED) {
    if (!ntpSyncedOnce || (millis() - lastNtpSyncAttempt > 15000)) {
      lastNtpSyncAttempt = millis();
      configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "0.pl.pool.ntp.org", "time.nist.gov");
    }
  } else {
    // Reconnect Wi-Fi in background if disconnected
    if (millis() - lastNtpSyncAttempt > 10000) {
      lastNtpSyncAttempt = millis();
      WiFi.begin(wifiSSID, wifiPass);
    }
  }
}

// Render Page 1: PURE BOLD Vector Digital Clock (Starts DIM & RED by Default!)
void drawLargeCleanClock() {
  spr.fillScreen(TFT_BLACK); // Solid Pitch Black Background

  int width = spr.width();
  int height = spr.height();

  updateCachedTime();

  int d1 = cachedHour / 10;
  int d2 = cachedHour % 10;
  int d3 = cachedMin / 10;
  int d4 = cachedMin % 10;

  int digitWidth = 92;
  int digitHeight = 184;
  int spacing = 16;
  int startX = (width - (4 * digitWidth + 3 * spacing)) / 2;
  int startY = (height - digitHeight) / 2;

  uint16_t currentColor = clockColorPalette[clockColorIdx];

  // Draw 4 Large Extra BOLD Vector Digits in Selected Remote Theme Color!
  drawDigitalSegmentDigit(startX,                            startY, digitWidth, digitHeight, d1, currentColor);
  drawDigitalSegmentDigit(startX + digitWidth + spacing,     startY, digitWidth, digitHeight, d2, currentColor);
  drawDigitalSegmentDigit(startX + 2*(digitWidth + spacing), startY, digitWidth, digitHeight, d3, currentColor);
  drawDigitalSegmentDigit(startX + 3*(digitWidth + spacing), startY, digitWidth, digitHeight, d4, currentColor);
}

// Render Page 0: System Telemetry Info HUD
void drawSystemTelemetryHUD() {
  spr.fillScreen(0x0842); // Dark slate blue background

  int width = spr.width();
  int height = spr.height();

  // Header Banner
  spr.fillRect(0, 0, width, 30, 0x000F);
  spr.drawFastHLine(0, 30, width, 0x07E0);
  spr.setTextColor(TFT_GREEN, 0x000F);
  spr.setTextSize(2);
  spr.drawString("ESP32-S3 SYSTEM TELEMETRY INFO", 10, 6);

  // Live Stats
  uint32_t freeHeap = ESP.getFreeHeap();
  uint32_t totalHeap = ESP.getHeapSize();
  uint32_t freePsram = ESP.getFreePsram();
  uint32_t totalPsram = ESP.getPsramSize();
  uint32_t uptimeSec = millis() / 1000;

  // Left Telemetry Box
  spr.drawRect(10, 40, 225, 145, 0x07E0);
  spr.fillRect(11, 41, 223, 20, 0x01E0);
  spr.setTextColor(TFT_WHITE, 0x01E0);
  spr.setTextSize(1);
  spr.drawString("SYSTEM METRICS", 20, 46);

  spr.setTextColor(TFT_CYAN, 0x0842);
  spr.setCursor(20, 68);
  spr.printf("FPS RATE    : %.1f FPS", currentFPS);
  spr.setCursor(20, 84);
  spr.printf("FRAME TIME  : %.2f ms", frameRenderTimeMs);
  spr.setCursor(20, 100);
  spr.printf("CPU CLOCK   : %d MHz (Dual)", ESP.getCpuFreqMHz());
  spr.setCursor(20, 116);
  spr.printf("FREE PSRAM  : %d KB", freePsram / 1024);
  spr.setCursor(20, 132);
  spr.printf("FLASH SIZE  : 16 MB QIO");
  spr.setCursor(20, 148);
  spr.printf("UPTIME      : %02d:%02d:%02d", uptimeSec/3600, (uptimeSec%3600)/60, uptimeSec%60);

  // Right Box: HARDWARE & ESP-NOW STATUS
  spr.drawRect(245, 40, 225, 145, 0x07E0);
  spr.fillRect(246, 41, 223, 20, 0x01E0);
  spr.setTextColor(TFT_WHITE, 0x01E0);
  spr.drawString("REMOTE CONTROL MAPPINGS", 255, 46);

  spr.setTextColor(TFT_GREEN, 0x0842);
  spr.setCursor(255, 68);
  spr.printf("BTN 1: PAGE TOGGLE");
  spr.setCursor(255, 84);
  spr.printf("BTN 2: BRIGHTNESS (%d)", screenBrightness);
  spr.setCursor(255, 100);
  spr.printf("BTN 3: CLOCK COLOR (%d)", clockColorIdx);

  // ESP-NOW Status & Fixed Channel 1
  spr.setCursor(255, 116);
  spr.setTextColor(0xF81F, 0x0842);
  spr.printf("NTP SYNC  : %s", ntpSyncedOnce ? "CONNECTED" : "SYNCING...");

  // PSRAM Bar Gauge
  float psramPct = (totalPsram > 0) ? 100.0f * (1.0f - (float)freePsram / totalPsram) : 0.0f;
  spr.drawRect(255, 134, 205, 12, TFT_WHITE);
  spr.fillRect(257, 136, (int)(201.0f * (psramPct / 100.0f)), 8, TFT_GREEN);

  // Bottom Box: Telemetry Status Overview
  spr.drawRect(10, 195, 460, 105, 0x07E0);
  spr.fillRect(11, 196, 458, 18, 0x01E0);
  spr.setTextColor(TFT_WHITE, 0x01E0);
  spr.drawString("SYSTEM HARDWARE TELEMETRY HUD & REMOTE STATUS", 20, 200);

  spr.setTextColor(TFT_GREEN, 0x0842);
  spr.setCursor(20, 225);
  spr.printf("STATUS: ONLINE & FULLY OPERATIONAL");
  spr.setCursor(20, 245);
  spr.printf("ESP-NOW TRANSMITTER: C3 REMOTE (ALL 3 BTNS ACTIVE)");
  spr.setCursor(20, 265);
  spr.printf("SYSTEM HEAP FREE: %d KB / %d KB", freeHeap / 1024, totalHeap / 1024);

  // Footer Navigation Hint
  spr.fillRect(0, height - 18, width, 18, 0x000F);
  spr.setTextColor(TFT_YELLOW, 0x000F);
  spr.setTextSize(1);
  spr.drawString("BOOT Pin0 / ESP-NOW C3 -> Toggle Screen Page", 15, height - 14);
}

// Debounce BOOT button press (GPIO 0)
bool checkButtonPress() {
  static uint32_t lastDebounceTime = 0;
  static bool lastState = HIGH;
  bool reading = digitalRead(PIN_BOOT);

  if (reading != lastState) {
    lastDebounceTime = millis();
    lastState = reading;
  }

  if ((millis() - lastDebounceTime) > 35) {
    static bool buttonState = HIGH;
    if (reading != buttonState) {
      buttonState = reading;
      if (buttonState == LOW) {
        return true;
      }
    }
  }
  return false;
}

// Wi-Fi Connection & ESP-NOW Setup
void setupWiFiAndEspNow() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(wifiSSID, wifiPass);
  
  // Disable Wi-Fi Modem Sleep completely for 100% Radio Uptime!
  esp_wifi_set_ps(WIFI_PS_NONE);

  if (esp_now_init() == ESP_OK) {
    Serial.println("✅ ESP-NOW Receiver Initialized with Wi-Fi NTP Auto-Sync!");
    esp_now_register_recv_cb(OnEspNowDataRecv);
  } else {
    Serial.println("❌ ESP-NOW Init Failed!");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOOT, INPUT_PULLUP);

  pixel.begin();
  pixel.setBrightness(15);
  setSoftLedColor(1);

  lcd.init();
  lcd.setRotation(1); // Landscape mode (480x320)
  
  // START DEFAULT DIM BRIGHTNESS (40) ON BOOT!
  lcd.setBrightness(screenBrightness);

  // Create 480x320 16-bit color sprite in 8MB Octal PSRAM safely!
  spr.setPsram(true);
  spr.setColorDepth(16);
  spr.createSprite(lcd.width(), lcd.height());

  setupWiFiAndEspNow();

  lastFrameTimeUs = micros();
  Serial.println("Antigravity S3 Default Dim Red Night Clock Initialized");
}

void loop() {
  uint32_t nowUs = micros();
  uint32_t deltaUs = nowUs - lastFrameTimeUs;
  lastFrameTimeUs = nowUs;

  if (deltaUs > 0) {
    frameRenderTimeMs = deltaUs / 1000.0f;
    float instantFPS = 1000000.0f / deltaUs;
    currentFPS = currentFPS * 0.9f + instantFPS * 0.1f;
  }

  if (checkButtonPress()) {
    currentPage = (currentPage + 1) % NUM_PAGES;
  }

  // Detect Atomic Page Transition
  if (currentPage != lastRenderedPage) {
    lastRenderedPage = currentPage;
    setSoftLedColor(currentPage);
    spr.fillScreen(TFT_BLACK);
    spr.pushSprite(0, 0);
    lcd.clear(TFT_BLACK);
    Serial.printf("Atomic Page Switch -> %d\n", currentPage);
  }

  // Render active page cleanly
  if (currentPage == 0) {
    drawSystemTelemetryHUD();
  } else {
    drawLargeCleanClock();
  }

  spr.pushSprite(0, 0);

  delay(16); // 60 FPS
}
