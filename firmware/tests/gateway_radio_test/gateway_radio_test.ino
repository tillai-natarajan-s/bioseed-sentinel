// BioSeed Sentinel - GATEWAY RADIO TEST
// Board: ESP32 Dev Module     Radio: SX1278 (Ra-02) 433 MHz
// Library: "LoRa" by Sandeep Mistry
//
// Wiring  SX1278 SCK->18  MISO->19  MOSI->23  NSS->5  RESET->14  DIO0->26
//         3.3V->3V3  GND->GND  ANT->433 MHz antenna (connect BEFORE power)
//
// What it does:
//   1. Reads the SX1278 version register directly over SPI (should be 0x12)
//   2. Starts LoRa at 433.5 MHz
//   3. Listens and prints any packet received, with RSSI/SNR
//   4. Prints "listening..." every 10 s so you know it is alive

#include <SPI.h>
#include <LoRa.h>

const int PIN_NSS = 5, PIN_RST = 14, PIN_DIO0 = 26;
const long FREQ_HZ = 433500000;

uint8_t readReg(uint8_t addr) {
  digitalWrite(PIN_NSS, LOW);
  SPI.transfer(addr & 0x7F);
  uint8_t v = SPI.transfer(0x00);
  digitalWrite(PIN_NSS, HIGH);
  return v;
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("=== Gateway radio test ===");

  // Step 1: raw SPI check
  pinMode(PIN_NSS, OUTPUT); digitalWrite(PIN_NSS, HIGH);
  pinMode(PIN_RST, OUTPUT);
  digitalWrite(PIN_RST, LOW);  delay(10);
  digitalWrite(PIN_RST, HIGH); delay(10);
  SPI.begin(18, 19, 23, PIN_NSS);
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  uint8_t ver = readReg(0x42);
  SPI.endTransaction();
  Serial.printf("SX1278 version register: 0x%02X  ", ver);
  if (ver == 0x12)      Serial.println("-> OK, radio found");
  else if (ver == 0x00) Serial.println("-> FAIL: reads 0x00 (check MISO, 3.3V, GND)");
  else if (ver == 0xFF) Serial.println("-> FAIL: reads 0xFF (check MISO, NSS, power)");
  else                  Serial.println("-> FAIL: unexpected value (check SPI wiring)");

  // Step 2: start LoRa
  LoRa.setPins(PIN_NSS, PIN_RST, PIN_DIO0);
  if (!LoRa.begin(FREQ_HZ)) {
    Serial.println("LoRa.begin FAILED - fix wiring and press EN");
    while (1) delay(1000);
  }
  LoRa.setSpreadingFactor(9);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.enableCrc();
  Serial.println("LoRa.begin OK at 433.5 MHz, SF9, BW125");
  Serial.println("Listening for packets...");
}

void loop() {
  static unsigned long last = 0;
  int len = LoRa.parsePacket();
  if (len) {
    Serial.printf("Packet: %d bytes  RSSI %d dBm  SNR %.1f dB  data:",
                  len, LoRa.packetRssi(), LoRa.packetSnr());
    while (LoRa.available()) Serial.printf(" %02X", LoRa.read());
    Serial.println();
  }
  if (millis() - last > 10000) {
    last = millis();
    Serial.printf("listening... (noise RSSI %d dBm)\n", LoRa.rssi());
  }
}
