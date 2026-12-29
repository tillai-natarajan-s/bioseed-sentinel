// BioSeed Sentinel - NODE (ESP32 30-pin + SX1278 433 MHz + OLED + 3 LEDs)
// Libraries (Library Manager):
//   "LoRa" by Sandeep Mistry
//   "Adafruit SSD1306" by Adafruit (installs "Adafruit GFX Library" too)
// Board: ESP32 Dev Module    Power: power bank -> ESP32 USB
//
// Wiring
//   SX1278 : SCK18 MISO19 MOSI23 NSS5 RESET14 DIO0-26 3.3V->3V3 GND->GND ANT->433 MHz antenna
//   OLED   : VCC->3V3 GND->GND SDA->21 SCL->22  (SSD1306 128x64, I2C addr 0x3C)
//   Sensor : GPIO25 -> 10k RREF -> GPIO34 (junction) -> electrode 1 ; GPIO27 -> electrode 2
//   LEDs   : GPIO13 green (wet/OK), GPIO33 yellow (sending), GPIO4 red (dry/fault)
//            each through 220-330 ohm resistor to LED +, LED - to GND
//
// Sends the same 10-byte packet as before, so gateway v2 works unchanged.

#include <SPI.h>
#include <LoRa.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---------------- settings ----------------
const uint8_t  NODE_ID  = 1;
const long     FREQ_HZ  = 433500000;    // must match gateway
const int      SF       = 9;
const int      TX_DBM   = 10;           // India 433 MHz limit (10 mW)
const uint32_t SEND_EVERY_MS = 20000;   // demo: every 20 s
const float    RREF     = 10000.0;      // 10k reference resistor - measure yours and enter exact value

// Self-calibration (same idea as gateway v2)
const float    WET_JUMP   = 1.30;       // conductance rise >30 % = watering
const uint32_t SETTLE_MS  = 90000;      // demo: settle 90 s after watering
const float    DRY_PCT    = 40.0;       // < 50 % of field capacity -> DRY
// Fallback thresholds (ohm) before first calibration - tune after first soil readings
uint32_t R_WET = 50000, R_DRY = 120000;   // widened for demo soil

// ---------------- pins ----------------
const int PIN_A = 25, PIN_B = 27, PIN_SENSE = 34;
const int LED_G = 13, LED_Y = 33, LED_R = 4;

Adafruit_SSD1306 oled(128, 64, &Wire, -1);
bool oledOk = false;

struct __attribute__((packed)) Packet {
  uint8_t  id;
  uint16_t seq;
  uint32_t rsOhm;
  uint16_t vccMv;
  uint8_t  health;
};

uint16_t seq = 0;
float lastG = 0, gFc = 0;
bool settling = false; uint32_t wetAt = 0;

// ---------------- sensing ----------------
float readFrac() {
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(PIN_SENSE);
  return (mv / 8.0f) / 3300.0f;
}

void measure(uint32_t &rsOut, uint8_t &healthOut) {
  float rsSum = 0, hSum = 0; int good = 0;
  for (int i = 0; i < 4; i++) {
    pinMode(PIN_A, OUTPUT); pinMode(PIN_B, OUTPUT);
    digitalWrite(PIN_A, HIGH); digitalWrite(PIN_B, LOW);   // phase +
    delay(2);
    float v1 = constrain(readFrac(), 0.0f, 1.0f);
    digitalWrite(PIN_A, LOW);  digitalWrite(PIN_B, HIGH);  // phase - (equal time)
    delay(2);
    float v2 = constrain(readFrac(), 0.0f, 1.0f);
    digitalWrite(PIN_B, LOW);
    pinMode(PIN_A, INPUT); pinMode(PIN_B, INPUT);          // no current between readings

    hSum += v1 + v2;
    if (!(v1 > 0.93 && v2 < 0.07) && !(v1 < 0.07 && v2 > 0.93)) {   // ESP32 ADC cannot reach the rails
      float r1 = RREF * v1 / (1.0f - v1);
      float r2 = RREF * (1.0f - v2) / v2;
      rsSum += (r1 + r2) / 2.0f; good++;
    }
    delay(5);
  }
  rsOut = good ? (uint32_t)(rsSum / good) : 0xFFFFFFFFUL;
  healthOut = (uint8_t)constrain(hSum / 4.0f * 100.0f, 0.0f, 255.0f);
}

// ---------------- display / LEDs ----------------
void setLeds(bool g, bool y, bool r) {
  digitalWrite(LED_G, g); digitalWrite(LED_Y, y); digitalWrite(LED_R, r);
}

void show(uint32_t rs, float pct, const char *state, bool fault) {
  if (!oledOk) return;
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);  oled.print("BioSeed Node "); oled.print(NODE_ID);
  oled.setCursor(0, 12); oled.print("Rs: ");
  if (fault) oled.print("OPEN");
  else if (rs >= 1000) { oled.print(rs / 1000.0f, 1); oled.print(" kohm"); }
  else { oled.print(rs); oled.print(" ohm"); }
  oled.setCursor(0, 24); oled.print("Moist: ");
  if (pct >= 0) { oled.print(pct, 0); oled.print("% of FC"); } else oled.print("(not calibrated)");
  oled.setTextSize(2);
  oled.setCursor(0, 38); oled.print(state);
  oled.setTextSize(1);
  oled.setCursor(0, 56); oled.print("TX #"); oled.print(seq); oled.print(" 433.5MHz");
  oled.display();
}

// ---------------- main cycle ----------------
void cycle() {
  Packet p;
  p.id = NODE_ID; p.seq = seq;
  uint32_t rsTmp; uint8_t hTmp;
  measure(rsTmp, hTmp);
  p.rsOhm = rsTmp; p.health = hTmp;
  p.vccMv = 3300;

  bool fault = (p.rsOhm == 0xFFFFFFFFUL);
  float pct = -1;
  const char *state;

  if (fault) {
    state = "FAULT";
  } else {
    float g = 1.0f / (float)p.rsOhm;
    if (lastG > 0 && g > lastG * WET_JUMP) { settling = true; wetAt = millis(); }
    if (settling && millis() - wetAt >= SETTLE_MS) { gFc = g; settling = false; }
    lastG = g;

    if (gFc > 0) {
      pct = 100.0f * g / gFc;
      state = (pct < DRY_PCT) ? "DRY" : (pct > 85 ? "WET" : "OK");
    } else {
      state = (p.rsOhm > R_DRY) ? "DRY" : (p.rsOhm < R_WET ? "WET" : "OK");
    }
    if (settling) state = "WATERED";
  }

  // LEDs: green = wet/ok, red = dry or fault
  if (fault)                         setLeds(false, false, true);
  else if (strcmp(state, "DRY") == 0) setLeds(false, false, true);
  else                               setLeds(true,  false, false);

  show(p.rsOhm, pct, state, fault);

  // send twice; yellow LED lights while sending
  digitalWrite(LED_Y, HIGH);
  for (int k = 0; k < 2; k++) {
    LoRa.beginPacket();
    LoRa.write((const uint8_t *)&p, sizeof(p));
    LoRa.endPacket();
    if (k == 0) delay(random(300, 1200));
  }
  digitalWrite(LED_Y, LOW);
  seq++;

  Serial.printf("TX seq=%u  Rs=%lu ohm  health=%u  state=%s\n",
                p.seq, (unsigned long)p.rsOhm, p.health, state);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== BioSeed node (ESP32 + OLED) ===");

  pinMode(LED_G, OUTPUT); pinMode(LED_Y, OUTPUT); pinMode(LED_R, OUTPUT);
  setLeds(true, true, true); delay(500); setLeds(false, false, false);   // LED self-test

  pinMode(PIN_A, INPUT); pinMode(PIN_B, INPUT);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_SENSE, ADC_11db);
  randomSeed(esp_random());

  Wire.begin(21, 22);
  oledOk = oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (oledOk) {
    oled.clearDisplay(); oled.setTextColor(SSD1306_WHITE);
    oled.setTextSize(1); oled.setCursor(0, 0); oled.println("BioSeed Sentinel");
    oled.println("Starting radio...");
    oled.display();
  } else {
    Serial.println("OLED not found (check SDA21/SCL22, address 0x3C) - continuing without it");
  }

  LoRa.setPins(5, 14, 26);
  if (!LoRa.begin(FREQ_HZ)) {
    Serial.println("LoRa init failed - check wiring");
    if (oledOk) { oled.println("LoRa FAILED"); oled.display(); }
    while (1) { digitalWrite(LED_R, !digitalRead(LED_R)); delay(250); }  // red blinks
  }
  LoRa.setSpreadingFactor(SF);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.setTxPower(TX_DBM);
  LoRa.enableCrc();
  Serial.println("Radio ready at 433.5 MHz. Sending every 20 s.");
  cycle();
}

void loop() {
  static uint32_t last = millis();
  if (millis() - last >= SEND_EVERY_MS) { last = millis(); cycle(); }
}
