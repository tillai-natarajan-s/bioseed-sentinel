# BioSeed Sentinel — Recoverable-Head Transient Soil-Moisture Sensing Node

**Team Iconic · Chennai Institute of Technology**
Finalist, **EcoCircuit — Techfest 2026-27, IIT Bombay** (biodegradable electronics challenge)

> **Recover the brain. Leave the body.**

A soil-moisture node for smallholder farms. The part that goes into the soil is made of natural and transient materials. All the electronics sit in a snap-off head that is recovered and reused every season.

![Prototype setup](media/prototype_setup.jpg)

---

## The problem
- 86.21% of Indian farm holdings are small or marginal (< 2 ha).
- Soil sensors save water, but they are built to last years while a farmer needs one season of data.
- Nodes must be dug out before ploughing. In practice they get crushed and stay in the soil as e-waste (FR4, lead solder, ABS, lithium).

## The solution: two zones with opposite jobs

| Zone | What it is | End of life |
|---|---|---|
| **Body** (in soil) | Areca palm sheath spine, beeswax insulation, two zinc strips that are both the sensor and the wiring | Areca and wax biodegrade. Zinc is a transient metal that corrodes into ZnO / Zn²⁺, a crop micronutrient. Ploughing is the designed trigger. |
| **Head** (above soil) | ESP32 + SX1278 LoRa + OLED + status LEDs | Snapped off at harvest and reused next season |
| **Gateway** (field edge) | ESP32 + SX1278 | Permanent and shared; self-calibrates and alerts the farmer |

![Waxed stake](media/waxed_stake.jpg)

---

## How the sensing works
The soil between the two zinc strips acts as a moisture-dependent resistor. Wet soil has more ions, so its resistance is lower.

```
GPIO25 ── 10 kΩ ──●── zinc strip 1 ~~ soil ~~ zinc strip 2 ── GPIO27
                  │
               GPIO34 (ADC)
```

**Bipolar ratiometric measurement**
1. Phase +: GPIO25 HIGH, GPIO27 LOW → read v1 → `Rs = Rref · v1 / (1 − v1)`
2. Phase −: GPIO25 LOW, GPIO27 HIGH → read v2 → `Rs = Rref · (1 − v2) / v2`
3. Average both, repeat 4×, then set both pins to high impedance.

Why it is done this way:
- **No net DC**, so the zinc does not polarise or corrode faster.
- **Battery-independent**, because each reading is a fraction of the same supply.
- **Self-diagnosis**: with healthy electrodes `v1 + v2 ≈ 1`. An open circuit triggers **ELECTRODE FAULT**.

**Field-capacity self-calibration.** A conductance jump of more than 30% means the plot was watered. After the soil settles, that reading becomes the plot's 100% reference. Moisture is then reported as a % of field capacity (DRY < 40%, WET > 85%). This cancels out soil type, salinity and fertiliser effects.

---

## Hardware

### Node pinout (ESP32 30-pin DevKit)
| Part | Pin | ESP32 |
|---|---|---|
| SX1278 Ra-02 | SCK / MISO / MOSI | GPIO18 / 19 / 23 |
| | NSS / RESET / DIO0 | GPIO5 / 14 / 26 |
| | 3.3V / GND | 3V3 / GND |
| OLED SSD1306 (I²C 0x3C) | SDA / SCL | GPIO21 / 22 |
| LEDs (220–330 Ω each) | Green / Yellow / Red | GPIO13 / 33 / 4 |
| Sensor drive | via 10 kΩ reference | GPIO25 |
| Sensor read | junction + zinc strip 1 | GPIO34 (ADC) |
| Sensor return | zinc strip 2 | GPIO27 |

The gateway uses the same SX1278 wiring on its own ESP32.

### Radio settings
433.5 MHz · SF9 · BW 125 kHz · CR 4/5 · CRC on · 10 dBm.
433.05–434.79 MHz is licence-exempt in India at low power.

### Packet (10 bytes, packed)
| Field | Type | Meaning |
|---|---|---|
| `id` | uint8 | Node ID |
| `seq` | uint16 | Sequence number (gateway removes duplicates) |
| `rsOhm` | uint32 | Soil resistance in Ω (`0xFFFFFFFF` = open / fault) |
| `vccMv` | uint16 | Supply voltage in mV |
| `health` | uint8 | (v1 + v2) × 100, ≈ 100 when electrodes are healthy |

Each packet is sent twice per cycle (every 20 s in demo mode).

---

## Measured results (bench prototype, Dec 2026)
| Test | Result |
|---|---|
| Stake in air | ~200 kΩ, node shows **FAULT** |
| Window in water | 1.7 kΩ, v1 + v2 ≈ 1.00 |
| Wet soil, end-to-end | 8.1–8.5 kΩ, gateway raises **WET** alert |
| LoRa link | RSSI −76 to −83 dBm, SNR 12.5–13 dB |
| Beeswax coating (wet cloth) | Open circuit, insulation confirmed |

![Wax insulation test](media/wax_insulation_test.jpg)

---

## Repository layout
```
firmware/
  bioseed_node_esp32_oled/   Node: sensing, self-calibration, OLED, LEDs, LoRa TX
  bioseed_gateway_v2/        Gateway: RX, de-duplication, calibration, Tamil/English alerts, watchdog
  tests/
    node_hw_test/            OLED + radio + LEDs + sensor check
    gateway_radio_test/      SX1278 version register (0x12) check + listen
docs/                        Finals deck and Round 2 technical report
media/                       Prototype photos and explainer video
```

## Build and flash
1. Install **Arduino IDE** and the **esp32 by Espressif** board package.
2. Install the libraries: **LoRa** (Sandeep Mistry), **Adafruit SSD1306**, **Adafruit GFX**.
3. Choose **Tools → Board → ESP32 Dev Module**.
4. Flash `bioseed_node_esp32_oled` to the node and `bioseed_gateway_v2` to the gateway.
5. Open Serial Monitor at **115200** on the gateway.
6. Optional: set `WIFI_SSID` / `WIFI_PASS` in the gateway sketch for cloud upload. **Never commit real credentials.**

> Windows tip: keep the sketchbook outside OneDrive (e.g. `C:\Arduino`). Otherwise the build can fail with `LoRa.h: Invalid argument`.

---

## Prototype vs production
| | Prototype (this repo) | Production target |
|---|---|---|
| MCU | ESP32 DevKit | Low-power 8-bit MCU + bare LoRa IC on a small custom PCB |
| Power | USB power bank | 2 × zinc-air cells (no lithium) |
| Non-degradable mass | Dev boards (recovered) | ≈ 2 g head (estimate), recovered |
| Electronics left in soil | 0 g | 0 g |

## Roadmap
- Soil-burial and compost degradation tests (methods guided by ISO 17556 / ISO 20200; not certified)
- Plant-safety germination test (after OECD 208)
- Field pilot with an FPO near Chennai
- Firmware end-of-life radio shutdown and deep-sleep power budget
- Paper magnesium-air cell research

## Team Iconic
- **Tillai Natarajan S** (lead): firmware, hardware, integration
- **Sarumathi S**
- **Nuha M**
- **Srikanth R S**

Chennai Institute of Technology · CAMRI Research Group

*Icons build. Icons impact.*

## License
MIT. See [LICENSE](LICENSE).
