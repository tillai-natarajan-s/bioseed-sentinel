// BioSeed Sentinel - Gateway v2 (self-calibrating + farmer alerts)
// Board: ESP32 Dev Module     Radio: SX1278 (Ra-02) 433 MHz
// Library: "LoRa" by Sandeep Mistry
//
// Wiring  SX1278 SCK->18  MISO->19  MOSI->23  NSS->5  RESET->14  DIO0->26
//         3.3V->3V3  GND->GND  ANT->433 MHz antenna
//
// NEW in v2 (node code unchanged):
//  1. Field-capacity self-calibration: after a watering event the soil is
//     allowed to settle; that conductance becomes the node's own 100 %
//     reference. Moisture is then shown as % of field capacity, so no
//     soil-specific thresholds are needed.
//  2. Farmer alerts in English + Tamil.
//  3. System health alerts: node not reporting, electrode fault, low battery.

#include <SPI.h>
#include <LoRa.h>
#include <WiFi.h>
#include <HTTPClient.h>

// ---------------- settings ----------------
const long FREQ_HZ = 433500000;          // must match node
const int  SF      = 9;

#define DEMO 1                            // 1 = fast timings for live demo
#if DEMO
const unsigned long SETTLE_MS  = 90UL * 1000;        // settle after watering (demo: 90 s)
const unsigned long SILENT_MS  = 4UL * 60 * 1000;    // alert if no packet for 4 min
#else
const unsigned long SETTLE_MS  = 24UL * 3600 * 1000; // field: 24 h drainage
const unsigned long SILENT_MS  = 14UL * 3600 * 1000; // field: >2 missed 6-h reports
#endif

const float WET_JUMP     = 1.30;   // conductance rise >30 % = watering/rain event
const float DRY_PCT      = 40.0;   // below 50 % of field capacity -> irrigate
const float WET_PCT      = 85.0;   // above 85 % -> wet, no irrigation
const uint16_t LOW_BATT_MV = 2400;

// Fallback thresholds (ohm) before the first self-calibration
uint32_t R_WET = 50000, R_DRY = 120000;   // widened for demo soil

const char *WIFI_SSID = "your-wifi";
const char *WIFI_PASS = "your-password";
const char *TS_KEY    = "";        // ThingSpeak write key (optional)

// ---------------- data ----------------
struct __attribute__((packed)) Packet {
  uint8_t  id;
  uint16_t seq;
  uint32_t rsOhm;
  uint16_t vccMv;
  uint8_t  health;
};

const int MAXN = 8;
struct NodeState {
  bool     seen = false;
  int32_t  lastSeq = -1;
  unsigned long lastRx = 0;
  float    lastG = 0;            // last conductance (1/ohm)
  float    gFc = 0;              // field-capacity reference conductance
  bool     settling = false;
  unsigned long wetAt = 0;
  bool     silentAlerted = false;
};
NodeState nodes[MAXN];

// ---------------- helpers ----------------
void banner(const char *en, const char *ta) {
  Serial.println("  ---------------------------------------------");
  Serial.print  ("  >> "); Serial.println(en);
  Serial.print  ("  >> "); Serial.println(ta);
  Serial.println("  ---------------------------------------------");
}

void upload(const Packet &p, int rssi, float snr, float pct) {
  if (strlen(TS_KEY) == 0 || WiFi.status() != WL_CONNECTED) return;
  HTTPClient http;
  String url = "http://api.thingspeak.com/update?api_key=" + String(TS_KEY) +
               "&field1=" + String(p.rsOhm) + "&field2=" + String(p.vccMv) +
               "&field3=" + String(rssi) + "&field4=" + String(snr, 1) +
               "&field5=" + String(p.health) + "&field6=" + String(p.id) +
               "&field7=" + String(pct, 0);
  http.begin(url); http.GET(); http.end();
}

void handlePacket(const Packet &p, int rssi, float snr) {
  if (p.id >= MAXN) return;
  NodeState &n = nodes[p.id];
  if (n.lastSeq == p.seq) return;                 // duplicate (sent twice)
  n.lastSeq = p.seq; n.seen = true; n.lastRx = millis(); n.silentAlerted = false;

  Serial.printf("\nNode %u | packet %u | Rs %lu ohm | battery %u mV | health %u | RSSI %d dBm | SNR %.1f dB\n",
                p.id, p.seq, (unsigned long)p.rsOhm, p.vccMv, p.health, rssi, snr);

  // --- electrode fault ---
  if (p.rsOhm == 0xFFFFFFFFUL || p.health < 70 || p.health > 130) {
    banner("ELECTRODE FAULT - check node / sensor broken or pulled out",
           "சென்சார் பழுது - கருவியை சரிபார்க்கவும்");
    upload(p, rssi, snr, -1);
    return;
  }
  if (p.vccMv < LOW_BATT_MV)
    banner("LOW BATTERY - replace cells soon", "பேட்டரி குறைவு - விரைவில் மாற்றவும்");

  float g = 1.0f / (float)p.rsOhm;

  // --- self-calibration: detect watering, wait to settle, save field capacity ---
  if (n.lastG > 0 && g > n.lastG * WET_JUMP) {
    n.settling = true; n.wetAt = millis();
    Serial.println("  Watering / rain detected - learning field capacity after soil settles...");
  }
  if (n.settling && millis() - n.wetAt >= SETTLE_MS) {
    n.gFc = g; n.settling = false;
    Serial.printf("  Field capacity reference saved: %lu ohm = 100 %%\n", (unsigned long)p.rsOhm);
  }
  n.lastG = g;

  // --- decision ---
  float pct = -1;
  const char *en, *ta;
  if (n.gFc > 0) {
    pct = 100.0f * g / n.gFc;
    Serial.printf("  Moisture index: %.0f %% of field capacity (self-calibrated)\n", pct);
    if (pct < DRY_PCT)      { en = "DRY - irrigate today";          ta = "மண் காய்ந்துள்ளது - இன்று நீர் பாய்ச்சவும்"; }
    else if (pct > WET_PCT) { en = "WET - no irrigation needed";    ta = "மண் ஈரமாக உள்ளது - நீர் தேவையில்லை"; }
    else                    { en = "OK - moisture is good";         ta = "ஈரம் சரியாக உள்ளது"; }
  } else {
    Serial.println("  (not yet self-calibrated - using default thresholds; water once to calibrate)");
    if (p.rsOhm > R_DRY)      { en = "DRY - irrigate today";        ta = "மண் காய்ந்துள்ளது - இன்று நீர் பாய்ச்சவும்"; }
    else if (p.rsOhm < R_WET) { en = "WET - no irrigation needed";  ta = "மண் ஈரமாக உள்ளது - நீர் தேவையில்லை"; }
    else                      { en = "OK - moisture is good";       ta = "ஈரம் சரியாக உள்ளது"; }
  }
  char line[64]; snprintf(line, sizeof(line), "PLOT %u: %s", p.id, en);
  banner(line, ta);
  upload(p, rssi, snr, pct);
}

void checkSilence() {
  for (int i = 0; i < MAXN; i++) {
    NodeState &n = nodes[i];
    if (n.seen && !n.silentAlerted && millis() - n.lastRx > SILENT_MS) {
      n.silentAlerted = true;
      char line[64]; snprintf(line, sizeof(line), "NODE %d NOT REPORTING - check battery / node", i);
      banner(line, "சென்சாரிலிருந்து தகவல் வரவில்லை - சரிபார்க்கவும்");
    }
  }
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== BioSeed Sentinel gateway v2 ===");

  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("WiFi");
  for (int i = 0; i < 20 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print("."); }
  Serial.println(WiFi.status() == WL_CONNECTED ? " connected" : " not connected (serial only)");

  LoRa.setPins(5, 14, 26);
  if (!LoRa.begin(FREQ_HZ)) { Serial.println("LoRa init failed - check wiring"); while (1) delay(1000); }
  LoRa.setSpreadingFactor(SF);
  LoRa.setSignalBandwidth(125E3);
  LoRa.setCodingRate4(5);
  LoRa.enableCrc();
  Serial.println("Radio ready at 433.5 MHz. Waiting for nodes...");
}

void loop() {
  int len = LoRa.parsePacket();
  if (len == (int)sizeof(Packet)) {
    Packet p;
    LoRa.readBytes((uint8_t *)&p, sizeof(p));
    handlePacket(p, LoRa.packetRssi(), LoRa.packetSnr());
  } else if (len > 0) {
    while (LoRa.available()) LoRa.read();
  }
  checkSilence();
}
