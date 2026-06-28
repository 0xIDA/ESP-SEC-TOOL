# ESP-SEC-TOOL

**ESP32 WiFi/BLE Security Testing Toolkit**

A portable wireless security testing tool built for the ESP32-Wroom-32. It turns a single $5 board into a pocket-sized WiFi and BLE auditing device with a mobile-friendly web dashboard. No extra hardware needed. No apps to install. Just flash, connect, and open a browser.

```
 ESP32-Wroom-32                 Phone / Laptop
+-------------------+          +------------------+
| WiFi 2.4GHz       |  WiFi AP |                  |
| BLE 4.2           |--------->|  Mobile Dashboard|
| HTTP + WS Server  |<---------|  (any browser)   |
+-------------------+  192.168 |                  |
                          .4.1 +------------------+
```

---

## Features

### WiFi
- **Scanner** - Active scan across all 14 channels, discovers hidden networks, shows RSSI, channel, auth type (OPEN/WPA/WPA2/WPA3)
- **Deauth Jammer** - Sends forged 802.11 deauthentication frames to disconnect devices from a target AP using `esp_wifi_80211_tx`
- **Beacon Spam** - Floods the 2.4GHz spectrum with fake WiFi networks. Includes 5 pre-made SSID lists (Troll, Scary, Fake Free WiFi, Rickroll, FBI)

### BLE
- **Scanner** - Active BLE GAP scan with proper advertising data + scan response parsing for device names
- **Advertising Spam** - Floods BLE advertising channels with 20 rotating fake device names (AirPods, Beats, Galaxy Buds, etc.)
- **Device Spoof** - Clones a target device's advertising data and broadcasts it
- **Connection Jammer** - Repeatedly connects and disconnects to a target BLE device, preventing it from serving legitimate connections (BLE equivalent of WiFi deauth)

### Dashboard
- Mobile-first dark hacker theme with monospace terminal aesthetic
- Bottom tab navigation (WiFi / BLE / Log) optimized for thumb use
- Real-time WebSocket updates with HTTP polling fallback
- Captive portal DNS (auto-redirects to dashboard)
- Legal disclaimer on first load
- Reboot button
- Toggle scan buttons (tap to start, tap to stop)

---

## Hardware

| Requirement | Details |
|-------------|---------|
| Board | ESP32-Wroom-32 (any variant with 4MB flash) |
| Antenna | PCB antenna (built-in) |
| USB cable | Micro-USB for flashing and power |
| Phone | Any phone with WiFi and a browser |
| Extra hardware | None required |

The original ESP32-Wroom-32 (ESP32-D0WD-V3) is recommended. Some newer ESP32 variants (C3, C6, S3) may restrict raw 802.11 frame injection due to regulatory firmware changes.

---

## Prerequisites

### Install ESP-IDF v6.0.1

#### Windows
Download the official installer from [Espressif](https://docs.espressif.com/projects/esp-idf/en/v6.0.1/esp32/get-started/windows-install.html) or use the ESP-IDF Tools Installer:

```powershell
# Option 1: GUI installer
# Download from https://dl.espressif.com/dl/esp-idf-tools-installer/esp-idf-tools-installer-online.exe

# Option 2: Command line
mkdir C:\esp
cd C:\esp
git clone -b v6.0.1 --recursive https://github.com/espressif/esp-idf.git v6.0.1\esp-idf
cd v6.0.1\esp-idf
install.bat esp32
```

#### Linux / macOS
```bash
mkdir -p ~/esp
cd ~/esp
git clone -b v6.0.1 --recursive https://github.com/espressif/esp-idf.git
cd esp-idf
./install.sh esp32
```

After installation, activate the ESP-IDF environment:
```bash
# Linux / macOS
. ~/esp/esp-idf/export.sh

# Windows (PowerShell)
& C:\esp\v6.0.1\esp-idf\export.bat
```

---

## Build and Flash

1. Clone this repository:
```bash
git clone https://github.com/YOUR_USERNAME/ESP-SEC-TOOL.git
cd ESP-SEC-TOOL
```

2. Activate the ESP-IDF environment (see above).

3. Set the target and build:
```bash
idf.py set-target esp32
idf.py build
```

4. Connect your ESP32 via USB and flash:
```bash
# Replace COM3 with your serial port
# Windows: COM3, COM4, etc.
# Linux: /dev/ttyUSB0
# macOS: /dev/cu.SLAB_USBtoUART
idf.py -p COM3 flash monitor
```

5. Watch the serial output for the boot confirmation:
```
I (xxx) MAIN: All systems ready.
I (xxx) MAIN: Connect to WiFi AP: ESP-SEC-TOOL (pass: 12345678)
I (xxx) MAIN: Open http://192.168.4.1 in your browser
```

---

## Usage

1. On your phone, connect to WiFi network **ESP-SEC-TOOL** (password: `12345678`)
2. Open your browser to **http://192.168.4.1** (the captive portal should auto-redirect)
3. Accept the legal disclaimer
4. Use the **WiFi** tab to scan networks and run attacks
5. Use the **BLE** tab to scan BLE devices and run attacks
6. Use the **Log** tab to view activity history

### WiFi Scanning
The ESP32 has a single radio. When scanning all 14 channels, it briefly hops off the AP channel, causing a momentary WiFi disconnect. This is normal. The scan results are cached and delivered after the radio returns and your phone reconnects (within a few seconds). Tap "Stop" to cancel a scan at any time.

### Changing the AP Password
Edit `main/attack_common.h` and change:
```c
#define AP_SSID_DEFAULT     "ESP-SEC-TOOL"
#define AP_PASS_DEFAULT     "12345678"
```

---

## Project Structure

```
ESP-SEC-TOOL/
├── CMakeLists.txt              # Top-level project CMake
├── partitions.csv              # Custom partition table (2MB app)
├── sdkconfig.defaults          # WiFi + BT + HTTP server config defaults
├── LICENSE                     # MIT License
├── README.md                   # This file
└── main/
    ├── CMakeLists.txt          # Main component + embedded web assets
    ├── main.c                  # Entry point: init WiFi AP, HTTP, BLE
    ├── attack_common.h         # Shared types, attack state, constants
    ├── attack_common.c         # Event sender + global attack state
    ├── wifi_ap.c               # WiFi AP + STA init, captive portal DNS
    ├── web_server.c            # HTTP server + WebSocket + REST API fallback
    ├── cmd_handler.c           # JSON command parser and dispatcher
    ├── wifi_scanner.c          # Active WiFi scan (all 14 channels)
    ├── wifi_attacks.c          # Deauth jammer + beacon spam
    ├── ble_scanner.c           # BLE GAP active scan
    ├── ble_attacks.c           # Adv spam + spoof + connection jammer
    └── web/
        ├── index.html          # Mobile-first dashboard UI
        ├── style.css           # Dark hacker theme styles
        └── app.js              # WebSocket client + HTTP polling fallback
```

---

## Architecture

```
┌─────────────────────────────────────────────────────┐
│              ESP32-Wroom-32 (4MB Flash)              │
│                                                      │
│  ┌──────────┐   ┌──────────────┐   ┌───────────┐    │
│  │ WiFi AP  │   │  HTTP Server │   │  BLE      │    │
│  │ ESP-SEC  │──▶│  + WebSocket │◀──│  Bluedroid│    │
│  │ Captive  │   │  + REST API  │   │  Stack    │    │
│  │ Portal   │   └──────┬───────┘   └─────┬─────┘    │
│  │ DNS      │          │                 │          │
│  └──────────┘          ▼                 │          │
│  ┌──────────────────────────────────────────────┐   │
│  │           Command Dispatcher                 │   │
│  │   (JSON via WebSocket or HTTP POST)          │   │
│  └───┬──────────┬──────────┬──────────┬────────┘   │
│      │          │          │          │             │
│  ┌───▼───┐ ┌───▼───┐ ┌───▼───┐ ┌───▼─────┐         │
│  │WiFi   │ │WiFi   │ │BLE    │ │BLE      │         │
│  │Scanner│ │Attacks│ │Scanner│ │Attacks  │         │
│  │(scan) │ │(deauth│ │(GAP   │ │(spam +  │         │
│  │       │ │+ bn)  │ │ scan) │ │spoof+jam│         │
│  └───────┘ └───────┘ └───────┘ └─────────┘         │
└─────────────────────────────────────────────────────┘
         │ WiFi AP 192.168.4.1
         ▼
┌──────────────────┐
│  Phone / Laptop  │
│  Mobile dashboard│
│  (any browser)   │
└──────────────────┘
```

### Communication Protocol

Commands (browser to ESP32 via WebSocket or HTTP POST `/api/cmd`):
```json
{"cmd":"wifi_scan","action":"start"}
{"cmd":"wifi_scan","action":"stop"}
{"cmd":"wifi_deauth","action":"start","bssid":"AA:BB:CC:DD:EE:FF","channel":6}
{"cmd":"wifi_deauth","action":"stop"}
{"cmd":"wifi_beacon_spam","action":"start","ssids":["Fake1","Fake2","Fake3"]}
{"cmd":"wifi_beacon_spam","action":"stop"}
{"cmd":"ble_scan","action":"start","duration":0}
{"cmd":"ble_scan","action":"stop"}
{"cmd":"ble_adv_spam","action":"start","count":50}
{"cmd":"ble_adv_spam","action":"stop"}
{"cmd":"ble_spoof","action":"start","addr":"AA:BB:CC:DD:EE:FF"}
{"cmd":"ble_spoof","action":"stop"}
{"cmd":"ble_jam","action":"start","addr":"AA:BB:CC:DD:EE:FF"}
{"cmd":"ble_jam","action":"stop"}
{"cmd":"restart"}
```

Events (ESP32 to browser via WebSocket and HTTP GET `/api/events`):
```json
{"event":"wifi_scan_result","aps":[{"ssid":"...","bssid":"...","rssi":-55,"ch":6,"auth":"WPA2"}]}
{"event":"ble_scan_result","devices":[{"addr":"...","name":"AirPods","rssi":-60}]}
{"event":"scan_done","type":"wifi"}
{"event":"attack_status","attack":"deauth","status":"running","bssid":"...","ch":6}
```

---

## Limitations

- **Single radio**: The ESP32 has one 2.4GHz radio shared between WiFi and BLE. WiFi scanning across all channels briefly disconnects connected clients. This is a hardware limitation, not a bug.
- **No 5GHz**: The ESP32-Wroom-32 only supports 2.4GHz WiFi.
- **BLE jamming**: True RF-level BLE jamming is not possible with the standard BLE stack. The connection jammer achieves a similar disruptive effect by flooding the target's connection slots.
- **Deauth on newer chips**: `esp_wifi_80211_tx` works reliably on the original ESP32. Some newer variants (C3, C6, S3) may restrict raw frame injection.
- **Max 4 WS clients**: The WebSocket server supports up to 4 simultaneous browser connections.
- **AP password**: Change the default password in a production deployment.

---

## Roadmap

- [ ] iOS app (native wrapper around the WebSocket/HTTP API)
- [ ] Channel-specific WiFi scanning (scan only one channel to avoid disconnect)
- [ ] Packet capture export (pcap)
- [ ] Deauth detection and alerting
- [ ] PMKID capture for offline cracking
- [ ] Configurable AP settings via web UI
- [ ] OLED screen support for standalone operation

---

## Legal Disclaimer

This tool is designed for **authorized security testing and education only**. Only use it on networks and devices you own or have explicit written permission to test.

Jamming, deauthenticating, or interfering with wireless communications you do not own is **illegal** in most jurisdictions, including under:
- **USA**: FCC Title 47, Part 15 (jamming), 18 U.S.C. 1362 (interference)
- **EU**: Directive 2002/21/EC (electronic communications)
- **UK**: Wireless Telegraphy Act 2006

The authors and contributors of this project are not responsible for any misuse or damage caused by this tool. You alone are responsible for your actions.

---

## Credits

Built with [ESP-IDF v6.0.1](https://docs.espressif.com/projects/esp-idf/en/v6.0.1/) by Espressif Systems.

Inspired by:
- [ESP32 Marauder](https://github.com/justcallmekoko/ESP32Marauder) by justcallmekoko
- [ESP8266 Deauther](https://github.com/SpacehuhnTech/esp8266_deauther) by SpacehuhnTech

---

## License

MIT License - see [LICENSE](LICENSE) for details.
