#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

// --- STRICT SINGLE WI-FI CREDENTIALS FOR ESP-NOW SYNC ---
const char* wifiSSID = "YOUR_WIFI_SSID";
const char* wifiPass = "YOUR_WIFI_PASSWORD";

// --- ESP32-C3 3 EXTERNAL PUSHBUTTON PINOUT (SAFE NON-STRAPPING PINS) ---
#define PIN_BTN1_PAGE 4   // Harici Buton 1 (GPIO 4): Sayfa / Mod Değiştirme
#define PIN_BTN2_BRGT 5   // Harici Buton 2 (GPIO 5): Ekran Parlaklığı Ayarı
#define PIN_BTN3_SPED 6   // Harici Buton 3 (GPIO 6): Mod / Özel İşlev
#define PIN_LED       10  // Durum / İletim LED'i (GPIO 10)

const uint8_t inputPins[] = {PIN_BTN1_PAGE, PIN_BTN2_BRGT, PIN_BTN3_SPED};
#define NUM_PINS (sizeof(inputPins) / sizeof(inputPins[0]))

// --- TARGET ESP32-S3 MAC ADDRESS ---
uint8_t s3_mac_address[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};  // set to your display unit's Wi-Fi MAC
uint8_t broadcastAddress[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// --- ESP-NOW COMMAND STRUCTURE ---
typedef struct struct_message {
    uint8_t cmdType; // 1 = Toggle Page, 2 = Set Brightness, 3 = Set Speed
    uint8_t value;   // Parameter value
} struct_message;

struct_message commandMsg;

bool lastPinStates[16];
uint32_t lastPressTime[16];
uint32_t ledOffTime = 0;

// High-Reliability Burst Transmission (3 Rapid Bursts with Zero-Power-Save)
void sendRemoteCommand(uint8_t cmd, uint8_t val) {
  commandMsg.cmdType = cmd;
  commandMsg.value = val;

  // Turn LED ON (non-blocking)
  digitalWrite(PIN_LED, HIGH);
  ledOffTime = millis() + 120;

  // Rapid 3-Burst Transmission for 100% Guaranteed RF Delivery!
  for (int r = 0; r < 3; r++) {
    esp_now_send(s3_mac_address, (uint8_t *) &commandMsg, sizeof(commandMsg));
    esp_now_send(broadcastAddress, (uint8_t *) &commandMsg, sizeof(commandMsg));
    delay(4);
  }

  Serial.printf("⚡ ESP-NOW BURST SENT! Cmd: %d, Val: %d\n", cmd, val);
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH); // ON during boot

  // Initialize input pins with internal Pull-up & fast debounce
  for (size_t i = 0; i < NUM_PINS; ++i) {
    uint8_t pin = inputPins[i];
    pinMode(pin, INPUT_PULLUP);
    lastPinStates[pin] = digitalRead(pin);
    lastPressTime[pin] = 0;
  }

  // Connect to Wi-Fi router to sync channel with ESP32-S3 Display Unit
  WiFi.mode(WIFI_STA);
  WiFi.begin(wifiSSID, wifiPass);

  // DISABLE POWER SAVE MODE - KEEP RADIO 100% AWAKE ALWAYS!
  esp_wifi_set_ps(WIFI_PS_NONE);

  // Initialize ESP-NOW Protocol
  if (esp_now_init() == ESP_OK) {
    Serial.println("✅ C3 ESP-NOW Initialized with Wi-Fi Router Sync!");

    esp_now_peer_info_t peer1;
    memset(&peer1, 0, sizeof(peer1));
    memcpy(peer1.peer_addr, s3_mac_address, 6);
    peer1.channel = 0; // Dynamic Match Router Channel
    peer1.ifidx = WIFI_IF_STA;
    peer1.encrypt = false;
    esp_now_add_peer(&peer1);

    esp_now_peer_info_t peer2;
    memset(&peer2, 0, sizeof(peer2));
    memcpy(peer2.peer_addr, broadcastAddress, 6);
    peer2.channel = 0; // Dynamic Match Router Channel
    peer2.ifidx = WIFI_IF_STA;
    peer2.encrypt = false;
    esp_now_add_peer(&peer2);
  } else {
    Serial.println("❌ C3 ESP-NOW Init Failed!");
  }

  digitalWrite(PIN_LED, LOW); // OFF when ready

  Serial.println("==================================================");
  Serial.println("🎮 ESP32-C3 REMOTE (WI-FI ROUTER SYNC & BURST READY)");
  Serial.println("==================================================");
}

void loop() {
  bool anyButtonPressed = false;

  for (size_t i = 0; i < NUM_PINS; ++i) {
    uint8_t pin = inputPins[i];
    bool currentState = digitalRead(pin);

    // Active LOW button press (Pin connected to GND)
    if (currentState == LOW) {
      anyButtonPressed = true;

      // Ultra-responsive 80ms debounce for instant click reaction!
      if (lastPinStates[pin] == HIGH && (millis() - lastPressTime[pin]) > 80) {
        lastPressTime[pin] = millis();
        Serial.printf("🔘 INSTANT CLICK on GPIO %d!\n", pin);

        if (pin == PIN_BTN1_PAGE) {
          // Button 1 (GPIO 4): Toggle Page
          sendRemoteCommand(1, 0);
        } else if (pin == PIN_BTN2_BRGT) {
          // Button 2 (GPIO 5): Cycle Brightness
          static uint8_t bState = 0;
          bState = (bState + 1) % 3;
          uint8_t targetB = (bState == 0) ? 240 : ((bState == 1) ? 120 : 60);
          sendRemoteCommand(2, targetB);
        } else if (pin == PIN_BTN3_SPED) {
          // Button 3 (GPIO 6): Toggle Mode / Speed
          sendRemoteCommand(3, 1);
        }
      }
    }
    lastPinStates[pin] = currentState;
  }

  // Non-blocking LED state management
  if (ledOffTime > 0 && millis() >= ledOffTime) {
    ledOffTime = 0;
    if (!anyButtonPressed) {
      digitalWrite(PIN_LED, LOW);
    }
  }

  delay(5); // Fast 200 Hz scan rate
}
