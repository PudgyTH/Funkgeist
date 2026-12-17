/*
  Funkgeist - ein Wesen, das sich von WLAN-Netzen ernaehrt
  Hardware: C3-Mini (ESP32-C3) + SSD1306 OLED (0.66" 64x48 oder 0.96" 128x64)
  Bibliothek: U8g2 (Bibliotheksverwalter), ESP32-Boardpaket 3.x

  BOOT-Taste kurz  = streicheln
  BOOT-Taste lang  = Displaygroesse umschalten (wird gespeichert)
  Handy: WLAN "Funkgeist" (Passwort funkgeist123), dann http://192.168.4.1

  Es werden keine Netzwerknamen gespeichert, nur Pruefsummen der Router-Adressen.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Preferences.h>
#include <U8g2lib.h>
#if ESP_ARDUINO_VERSION_MAJOR < 3
#define rgbLedWrite neopixelWrite
#endif

const int LED_PIN = 7;          // onboard WS2812B (ggf. anpassen)
const int BUTTON_PIN = 9;       // BOOT-Taste
const int MAX_SEEN = 300;       // so viele Netze merkt er sich
const unsigned long SCAN_MS = 30000;
const unsigned long HUNGER_MS = 30000;
const unsigned long SAVE_MS = 300000;

U8G2 *oled = nullptr;
WebServer server(80);
Preferences prefs;

uint32_t seen[MAX_SEEN];
int seenCount = 0, seenNext = 0;
uint32_t eaten = 0;             // alle je gefressenen Netze = Erfahrung
int satiety = 60;               // 0..100
bool bigScreen = false;
bool dirty = false;
uint32_t dna = 0;               // aus der Chip-ID: jeder Geist sieht anders aus
int sdaPin = -1, sclPin = -1;
uint8_t oledAddr = 0x3C;

int lastMeal = 0;
unsigned long excitedUntil = 0, loveUntil = 0;
unsigned long lastScan = 0, lastHunger = 0, lastSave = 0, lastFrame = 0;
unsigned long pressedAt = 0;
bool wasPressed = false;

const char *stageName() {
  if (eaten < 5) return "Ei";
  if (eaten < 25) return "Baby";
  if (eaten < 75) return "Kind";
  if (eaten < 200) return "Teen";
  return "Geist";
}

int stage() {
  if (eaten < 5) return 0;
  if (eaten < 25) return 1;
  if (eaten < 75) return 2;
  if (eaten < 200) return 3;
  return 4;
}

const char *moodName() {
  if (millis() < loveUntil) return "verliebt";
  if (millis() < excitedUntil) return "begeistert";
  if (satiety < 15) return "schlaeft vor Hunger";
  if (satiety < 40) return "hungrig";
  return "zufrieden";
}

// ---------- Speicher ----------
void saveState() {
  prefs.putBytes("seen", seen, sizeof(seen));
  prefs.putInt("count", seenCount);
  prefs.putInt("next", seenNext);
  prefs.putUInt("eaten", eaten);
  prefs.putInt("sat", satiety);
  prefs.putBool("big", bigScreen);
  dirty = false;
  lastSave = millis();
}

void loadState() {
  prefs.begin("funkgeist", false);
  memset(seen, 0, sizeof(seen));
  if (prefs.isKey("seen")) prefs.getBytes("seen", seen, sizeof(seen));
  seenCount = prefs.getInt("count", 0);
  seenNext = prefs.getInt("next", 0);
  eaten = prefs.getUInt("eaten", 0);
  satiety = prefs.getInt("sat", 60);
  bigScreen = prefs.getBool("big", false);
}

// ---------- Futter ----------
uint32_t hashBssid(const uint8_t *b) {
  uint32_t h = 2166136261u;
  for (int i = 0; i < 6; i++) { h ^= b[i]; h *= 16777619u; }
  return h;
}

bool isNew(uint32_t h) {
  for (int i = 0; i < seenCount; i++) if (seen[i] == h) return false;
  seen[seenNext] = h;
  seenNext = (seenNext + 1) % MAX_SEEN;
  if (seenCount < MAX_SEEN) seenCount++;
  return true;
}

void handleScan() {
  int n = WiFi.scanComplete();
  if (n >= 0) {
    int meal = 0;
    for (int i = 0; i < n; i++) {
      if (isNew(hashBssid(WiFi.BSSID(i)))) meal++;
    }
    WiFi.scanDelete();
    if (meal > 0) {
      int before = stage();
      eaten += meal;
      satiety = min(100, satiety + meal * 6);
      lastMeal = meal;
      excitedUntil = millis() + 6000;
      dirty = true;
      if (stage() != before) saveState();
    }
  }
  if (n != WIFI_SCAN_RUNNING && millis() - lastScan > SCAN_MS) {
    lastScan = millis();
    WiFi.scanNetworks(true);
  }
}

// ---------- Display ----------
bool findOled() {
  const int pins[] = {8, 10, 6, 5, 4, 3, 2, 1, 0, 20, 21};
  for (int sda : pins) {
    for (int scl : pins) {
      if (sda == scl) continue;
      Wire.begin(sda, scl);
      Wire.setTimeOut(10);
      for (uint8_t a = 0x3C; a <= 0x3D; a++) {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0) {
          sdaPin = sda; sclPin = scl; oledAddr = a;
          Wire.end();
          return true;
        }
      }
      Wire.end();
    }
  }
  return false;
}

void startOled() {
  if (sdaPin < 0) return;
  if (oled) { oled->clearDisplay(); delete oled; Wire.end(); }
  if (bigScreen)
    oled = new U8G2_SSD1306_128X64_NONAME_F_HW_I2C(U8G2_R0, U8X8_PIN_NONE, sclPin, sdaPin);
  else
    oled = new U8G2_SSD1306_64X48_ER_F_HW_I2C(U8G2_R0, U8X8_PIN_NONE, sclPin, sdaPin);
  oled->setI2CAddress(oledAddr << 1);
  oled->begin();
}

void heart(int x, int y) {
  oled->drawDisc(x - 2, y, 2);
  oled->drawDisc(x + 2, y, 2);
  oled->drawTriangle(x - 4, y + 1, x + 5, y + 1, x, y + 6);
}

void draw() {
  if (!oled) return;
  unsigned long t = millis();
  int ox = bigScreen ? 32 : 0;
  int oy = bigScreen ? 8 : 0;
  bool excited = t < excitedUntil;
  bool sleeping = satiety < 15 && !excited && t >= loveUntil;
  int bob = sleeping ? 0 : (int)(2 * sin(t / (excited ? 90.0 : 400.0)));
  int cx = ox + 32, cy = oy + 24 + bob;

  oled->clearBuffer();
  oled->setFont(u8g2_font_4x6_tr);
  oled->drawStr(ox, oy + 6, stageName());
  oled->setCursor(ox + 44, oy + 6);
  oled->print(eaten);

  if (stage() == 0) {
    int w = (int)(sin(t / 150.0) * (eaten + 1) / 2);   // Ei wackelt
    oled->drawEllipse(cx + w, cy, 10, 13);
    for (uint32_t i = 0; i < eaten; i++)               // Risse
      oled->drawLine(cx + w - 8 + i * 4, cy - 2, cx + w - 6 + i * 4, cy + (i % 2 ? -6 : 2));
  } else {
    int r = 8 + stage() * 2;                            // waechst mit jeder Stufe
    int rx = r + (int)(dna % 4);
    int top = cy - r;

    switch ((dna >> 2) % 3) {
      case 0:   // Antenne
        oled->drawLine(cx, top, cx, top - 4);
        oled->drawDisc(cx, top - 4, 1);
        break;
      case 1:   // Hoerner
        oled->drawTriangle(cx - 9, top + 3, cx - 3, top + 1, cx - 9, top - 4);
        oled->drawTriangle(cx + 9, top + 3, cx + 3, top + 1, cx + 9, top - 4);
        break;
      default:  // Ohren
        oled->drawDisc(cx - r + 2, top + 2, 3);
        oled->drawDisc(cx + r - 2, top + 2, 3);
    }

    oled->drawFilledEllipse(cx, cy, rx, r);
    for (int x = cx - rx + 2; x < cx + rx - 2; x += 5)  // Geisterzipfel
      oled->drawDisc(x + ((t / 300) % 2), cy + r - 1, 2);

    oled->setDrawColor(0);                              // Gesicht ausstanzen
    int ex = 3 + (dna >> 4) % 3;
    bool blink = (t % 3500) < 150;
    if (sleeping || blink) {
      oled->drawHLine(cx - ex - 2, cy - 2, 4);
      oled->drawHLine(cx + ex - 1, cy - 2, 4);
    } else if ((dna >> 6) % 2) {
      oled->drawDisc(cx - ex, cy - 2, 2);
      oled->drawDisc(cx + ex, cy - 2, 2);
    } else {
      oled->drawBox(cx - ex - 1, cy - 4, 3, 5);
      oled->drawBox(cx + ex - 1, cy - 4, 3, 5);
    }
    if (excited) oled->drawDisc(cx, cy + 4, 3);                 // Mampf
    else if (satiety < 40) oled->drawHLine(cx - 2, cy + 4, 5);  // neutral
    else {                                                      // Laecheln
      oled->drawHLine(cx - 2, cy + 5, 5);
      oled->drawPixel(cx - 3, cy + 4);
      oled->drawPixel(cx + 3, cy + 4);
    }
    oled->setDrawColor(1);
  }

  if (t < loveUntil) heart(ox + 56, oy + 14 - (int)((t / 150) % 5));
  if (sleeping) oled->drawStr(ox + 52, oy + 16 - (int)((t / 500) % 4), "z");
  if (excited) {
    oled->setCursor(ox, oy + 16);
    oled->print("+");
    oled->print(lastMeal);
  }

  oled->drawFrame(ox, oy + 44, 64, 4);                  // Saettigung
  oled->drawBox(ox, oy + 44, satiety * 64 / 100, 4);
  oled->sendBuffer();
}

void updateLed() {
  uint8_t r = 0, g = 0, b = 0;
  if (millis() < loveUntil) { r = 30; b = 12; }
  else if (millis() < excitedUntil) { if ((millis() / 120) % 2) { g = 30; b = 30; } }
  else if (satiety < 15) b = 2 + (millis() / 200) % 8;
  else if (satiety < 40) { r = 14; g = 6; }
  else g = 6;
  rgbLedWrite(LED_PIN, r, g, b);
}

// ---------- Webseite ----------
void handleRoot() {
  String s = F("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
               "<meta http-equiv=refresh content=10><title>Funkgeist</title>"
               "<body style='font-family:sans-serif;background:#111;color:#eee;text-align:center'>"
               "<h1>&#128123; Funkgeist</h1>");
  s += "<p>Stufe: <b>" + String(stageName()) + "</b></p>";
  s += "<p>Stimmung: " + String(moodName()) + "</p>";
  s += "<p>Gefressene Netze: " + String(eaten) + "</p>";
  s += "<p>Satt: <meter min=0 max=100 value=" + String(satiety) + "></meter> " + String(satiety) + "%</p>";
  s += F("<form method=post action=/pet><button style='font-size:1.4em'>Streicheln</button></form>");
  server.send(200, "text/html", s);
}

void pet() {
  loveUntil = millis() + 3000;
}

void handlePet() {
  pet();
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleButton() {
  bool pressed = digitalRead(BUTTON_PIN) == LOW;
  if (pressed && !wasPressed) pressedAt = millis();
  if (!pressed && wasPressed) {
    unsigned long held = millis() - pressedAt;
    if (held > 1500) {
      bigScreen = !bigScreen;
      startOled();
      saveState();
    } else if (held > 30) {
      pet();
    }
  }
  wasPressed = pressed;
}

// ---------- Start ----------
void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  loadState();
  uint64_t mac = ESP.getEfuseMac();
  dna = hashBssid((const uint8_t *)&mac);
  Serial.begin(115200);
  if (findOled()) startOled();

  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("Funkgeist", "funkgeist123");
  server.on("/", HTTP_GET, handleRoot);
  server.on("/pet", HTTP_POST, handlePet);
  server.begin();

  WiFi.scanNetworks(true);
  lastScan = millis();
}

void loop() {
  server.handleClient();
  handleButton();
  handleScan();

  static unsigned long lastReport = 0;
  if (millis() - lastReport > 3000) {
    lastReport = millis();
    if (sdaPin < 0) Serial.println("OLED: nicht gefunden");
    else Serial.printf("OLED: SDA=%d SCL=%d Adresse=0x%02X\n", sdaPin, sclPin, oledAddr);
  }

  if (millis() - lastHunger > HUNGER_MS) {
    lastHunger = millis();
    if (satiety > 0) { satiety--; dirty = true; }
  }
  if (dirty && millis() - lastSave > SAVE_MS) saveState();

  if (millis() - lastFrame > 60) {
    lastFrame = millis();
    draw();
    updateLed();
  }
  delay(2);
}
