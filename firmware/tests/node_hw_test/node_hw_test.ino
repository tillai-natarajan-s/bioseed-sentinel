// BioSeed node - HARDWARE TEST (no gateway needed)
// Checks: OLED, SX1278 radio (version register + init + test transmit), 3 LEDs, sensor reading
// Libraries: "LoRa" (Sandeep Mistry), "Adafruit SSD1306" (+ Adafruit GFX)
// Board: ESP32 Dev Module. Serial Monitor 115200.

#include <SPI.h>
#include <LoRa.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

const int NSS = 5, RST = 14, DIO0 = 26;
const int LED_G = 13, LED_Y = 33, LED_R = 4;
const int PIN_A = 25, PIN_B = 27, PIN_SENSE = 34;
const float RREF = 10000.0;
const long FREQ_HZ = 433500000;

Adafruit_SSD1306 oled(128, 64, &Wire, -1);
bool oledOk = false, loraOk = false;
uint8_t ver = 0;

uint8_t readReg(uint8_t a) {
  digitalWrite(NSS, LOW); SPI.transfer(a & 0x7F); uint8_t v = SPI.transfer(0); digitalWrite(NSS, HIGH);
  return v;
}

float frac() { uint32_t mv = 0; for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(PIN_SENSE); return mv / 8.0f / 3300.0f; }

uint32_t readRs() {
  pinMode(PIN_A, OUTPUT); pinMode(PIN_B, OUTPUT);
  digitalWrite(PIN_A, HIGH); digitalWrite(PIN_B, LOW); delay(2); float v1 = frac();
  digitalWrite(PIN_A, LOW); digitalWrite(PIN_B, HIGH); delay(2); float v2 = frac();
  digitalWrite(PIN_B, LOW); pinMode(PIN_A, INPUT); pinMode(PIN_B, INPUT);
  if (v1 < 0.02 || v1 > 0.98 || v2 < 0.02 || v2 > 0.98) return 0xFFFFFFFF;
  return (uint32_t)((RREF * v1 / (1 - v1) + RREF * (1 - v2) / v2) / 2);
}

void setup() {
  Serial.begin(115200); delay(300);
  Serial.println("\n=== NODE HARDWARE TEST ===");

  // 1. LEDs
  pinMode(LED_G, OUTPUT); pinMode(LED_Y, OUTPUT); pinMode(LED_R, OUTPUT);
  Serial.println("LED test: green, yellow, red one by one");
  digitalWrite(LED_G, HIGH); delay(500); digitalWrite(LED_G, LOW);
  digitalWrite(LED_Y, HIGH); delay(500); digitalWrite(LED_Y, LOW);
  digitalWrite(LED_R, HIGH); delay(500); digitalWrite(LED_R, LOW);

  // 2. OLED
  Wire.begin(21, 22);
  oledOk = oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (!oledOk) oledOk = oled.begin(SSD1306_SWITCHCAPVCC, 0x3D);
  Serial.println(oledOk ? "OLED: OK" : "OLED: NOT FOUND (check SDA21, SCL22, 3V3, GND)");
  if (oledOk) { oled.clearDisplay(); oled.setTextColor(SSD1306_WHITE); oled.setTextSize(1);
                oled.setCursor(0, 0); oled.println("OLED OK"); oled.display(); }

  // 3. Radio raw SPI check
  pinMode(NSS, OUTPUT); digitalWrite(NSS, HIGH);
  pinMode(RST, OUTPUT); digitalWrite(RST, LOW); delay(10); digitalWrite(RST, HIGH); delay(10);
  SPI.begin(18, 19, 23, NSS);
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0)); ver = readReg(0x42); SPI.endTransaction();
  Serial.printf("SX1278 version: 0x%02X %s\n", ver, ver == 0x12 ? "(OK)" : "(FAIL - check wiring)");

  // 4. LoRa init
  LoRa.setPins(NSS, RST, DIO0);
  loraOk = LoRa.begin(FREQ_HZ);
  if (loraOk) { LoRa.setSpreadingFactor(9); LoRa.setSignalBandwidth(125E3); LoRa.setTxPower(10); LoRa.enableCrc(); }
  Serial.println(loraOk ? "LoRa init: OK at 433.5 MHz" : "LoRa init: FAILED");

  pinMode(PIN_A, INPUT); pinMode(PIN_B, INPUT);
  analogReadResolution(12); analogSetPinAttenuation(PIN_SENSE, ADC_11db);
}

void loop() {
  static uint32_t n = 0;
  uint32_t rs = readRs();

  bool txOk = false;
  if (loraOk) {
    digitalWrite(LED_Y, HIGH);
    LoRa.beginPacket(); LoRa.print("TEST "); LoRa.print(n); txOk = LoRa.endPacket();
    digitalWrite(LED_Y, LOW);
  }

  Serial.printf("#%lu  radio=%s  tx=%s  Rs=", n, loraOk ? "OK" : "FAIL", txOk ? "sent" : "fail");
  if (rs == 0xFFFFFFFF) Serial.println("OPEN"); else Serial.printf("%lu ohm\n", (unsigned long)rs);

  if (oledOk) {
    oled.clearDisplay(); oled.setTextSize(1); oled.setCursor(0, 0);
    oled.println("NODE HARDWARE TEST");
    oled.printf("OLED : OK\n");
    oled.printf("SX1278: 0x%02X %s\n", ver, ver == 0x12 ? "OK" : "FAIL");
    oled.printf("LoRa : %s\n", loraOk ? "OK 433.5MHz" : "FAILED");
    oled.printf("TX #%lu: %s\n", n, txOk ? "sent" : "fail");
    if (rs == 0xFFFFFFFF) oled.println("Rs: OPEN");
    else oled.printf("Rs: %.1f kohm\n", rs / 1000.0);
    oled.display();
  }
  digitalWrite(LED_G, loraOk && oledOk);
  digitalWrite(LED_R, !(loraOk && oledOk));
  n++;
  delay(3000);
}
