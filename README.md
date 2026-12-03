# 🎵 PUM PLAYER — ESP32 RFID/NFC Music Player

An ESP32-based smart music player featuring **NFC card interaction, DFPlayer Mini audio playback, physical control buttons, and a real-time web companion interface**. Connect your phone to the ESP32's Wi-Fi access point and control playback directly from a browser — no internet connection or separate mobile application required.

## ✨ Features

- **NFC/RFID Interaction:** Uses the PN532 module to detect NFC cards and unlock music playback.
- **Standalone Audio Playback:** Plays audio files using the DFPlayer Mini and a compatible microSD card.
- **Web Companion App:** Responsive browser-based interface hosted directly on the ESP32.
- **Real-Time Status Updates:** WebSocket communication keeps the player interface synchronized with the device.
- **Playback Controls:** Play, pause, resume, next track, and previous track.
- **Volume Control:** Adjust volume from the web interface or cycle through volume levels using a physical button.
- **Automatic Track Advancement:** Moves to the next track when the current track finishes.
- **Audio Fade Effect:** Implements a volume fade routine during selected track transitions and stopping.
- **Physical Buttons:** Dedicated buttons for playback, volume, next, and back.
- **Wi-Fi Access Point Mode:** Works locally without a router or internet connection.
- **Captive Portal Support:** Redirects several common connectivity-check URLs to the player interface.
- **Live Player Dashboard:** Displays track information, playback state, NFC lock status, volume, connection status, and the latest event.

## 🧰 Hardware Requirements

| Component | Purpose |
|---|---|
| ESP32 development board | Main controller and web server |
| PN532 NFC module | NFC card detection |
| DFPlayer Mini | Audio file playback |
| microSD card | Stores audio files for the DFPlayer Mini |
| NFC-compatible card or tag | Starts and stops playback |
| Speaker | Audio output, connected according to the DFPlayer setup |
| 4 push buttons | Playback, volume, next, and back |
| Suitable power supply | Powers the ESP32 and audio hardware |
| Jumper wires | Electrical connections |

## 🔌 Wiring Connections

### PN532 NFC Module — I²C

| PN532 Pin | ESP32 Pin |
|---|---|
| SDA | GPIO 21 |
| SCL | GPIO 22 |
| VCC | According to the module's supported voltage |
| GND | GND |

The sketch initializes I²C using `Wire.begin(21, 22)` and configures the PN532 module.

### DFPlayer Mini — UART2

| DFPlayer Mini | ESP32 |
|---|---|
| TX | GPIO 16 (RX2) |
| RX | GPIO 17 (TX2) |
| GND | GND |
| VCC | Suitable supply according to the module specifications |

Use an appropriate speaker connection and ensure the power supply can handle the audio module's current demand. Follow the DFPlayer Mini manufacturer's wiring recommendations; a suitable series resistor on the module's RX line may be needed.

### Physical Control Buttons

Each button connects its assigned GPIO to GND. The firmware uses `INPUT_PULLUP`, so a pressed button reads LOW.

| Button | ESP32 GPIO | Function |
|---|---:|---|
| Play/Pause | GPIO 32 | Pause or resume playback |
| Volume | GPIO 33 | Increase volume in steps and cycle back to zero |
| Next | GPIO 25 | Play the next track |
| Back | GPIO 26 | Play the previous track |

**Important:** Verify the power and logic-level requirements of your particular modules before connecting them.

## 📚 Required Arduino Libraries

Install the following libraries through the Arduino IDE Library Manager or their official distribution sources:

- `Adafruit PN532`
- `DFRobotDFPlayerMini`
- `ESPAsyncWebServer`
- `AsyncTCP`

The sketch also uses ESP32 core components, including `Arduino.h`, `Wire.h`, `WiFi.h`, `DNSServer.h`, and `HardwareSerial.h`.

Use compatible versions of the ESP32 Arduino core and asynchronous web-server libraries.

## ⚙️ How It Works

1. The ESP32 initializes the PN532 NFC reader and DFPlayer Mini.
2. It creates a Wi-Fi access point named `PUM PLAYER`.
3. The ESP32 starts a DNS server and hosts the companion interface on its web server.
4. Open the web interface from a connected phone or computer.
5. Tap an NFC card on the reader to unlock playback and start track 1.
6. Use the physical buttons or web interface to control playback and volume.
7. The web interface receives player-state updates through a WebSocket connection.
8. When a track finishes, the player advances to the next track. After the final track, playback stops and the player locks again.

**Current NFC behavior:** The supplied firmware detects NFC cards and records their UIDs, but it does not compare UIDs against an authorized-card list. Therefore, it should not be described as a secure, registered-card access-control system yet.

## 📱 Connect to the Web Companion App

The firmware currently uses these access-point settings:

| Setting | Value |
|---|---|
| Wi-Fi network | `PUM PLAYER` |
| Default password in the sketch | `pum12345` |
| Local interface | `http://192.168.4.1` |
| WebSocket endpoint | `/ws` |
| State API endpoint | `/api/state` |

### Connection steps

1. Upload the firmware to the ESP32.
2. Power on the project.
3. Connect your phone or computer to the `PUM PLAYER` Wi-Fi network.
4. Enter the configured access-point password.
5. Open `http://192.168.4.1` in your browser.
6. Tap an NFC card on the PN532 reader to start playback.
7. Use the interface to select tracks, adjust volume, and monitor player status.

The device runs its web interface locally. Internet access is not required. Some phones may display a warning because the access point has no internet connection; remain connected to the device network to use the interface.

## 🎼 Configure the Audio Tracks

The firmware defines four tracks:

| Track Number | Display Name |
|---:|---|
| 1 | Morning Drift |
| 2 | Neon Haze |
| 3 | Deep Pulse |
| 4 | Stellar Rise |

These are display names defined in the firmware, not names read from the audio files.

For the usual DFPlayer Mini numbered-file playback arrangement, prepare a compatible microSD card and organize the files according to the DFPlayer Mini documentation. For example, a common arrangement is:

```text
microSD/
└── mp3/
    ├── 0001.mp3
    ├── 0002.mp3
    ├── 0003.mp3
    └── 0004.mp3
```

Format and file naming requirements can vary by playback method and module/library version. Verify the numbered-file arrangement on your own hardware before relying on it.

## 🖥️ Web Interface Overview

The companion interface includes:

- A stylized animated vinyl player.
- Current track and playback information.
- NFC locked/unlocked status.
- Play/pause, next, and back controls.
- A volume slider.
- A four-track queue.
- A player status panel.
- Wi-Fi access-point and WebSocket connection indicators.
- A software NFC simulator for testing web commands.
- Buttons that send commands corresponding to the physical GPIO controls.
- A last-event message area.

The HTML, CSS, and JavaScript are embedded in the ESP32 firmware, so a separate website deployment is not required.

## 🔗 HTTP API and WebSocket

### State endpoint

Request:

```http
GET /api/state
```

The endpoint returns a JSON object representing the current player state. A typical response has this structure:

```json
{
  "playing": false,
  "paused": false,
  "unlocked": false,
  "track": 1,
  "volume": 30,
  "uid": "",
  "message": "Tap NFC card to unlock playback"
}
```

The values shown are an illustrative initial-state example, not a live response from a running device.

### WebSocket

The interface connects to:

```text
ws://192.168.4.1/ws
```

The firmware uses WebSocket messages to exchange player-state updates and commands. Commands include state requests, simulated NFC taps, playback control, track selection, and volume changes.

## 🛠️ Setup and Upload

1. Install the Arduino IDE and a compatible ESP32 board package.
2. Install the required libraries.
3. Insert a correctly prepared microSD card into the DFPlayer Mini.
4. Connect the PN532, DFPlayer Mini, buttons, and power supply according to the wiring tables.
5. Open the project sketch in Arduino IDE.
6. Select the correct ESP32 board and serial port.
7. Upload the firmware.
8. Open Serial Monitor at **115200 baud**.
9. Check that the PN532 and DFPlayer Mini initialize successfully.
10. Connect to the ESP32 access point and open the web interface.

The firmware intentionally halts during setup if the PN532 or DFPlayer Mini cannot be initialized. Check wiring, module configuration, power, and serial output if the device does not start.

## 🧪 Testing Checklist

- [ ] ESP32 boots and creates the Wi-Fi access point.
- [ ] PN532 is detected successfully.
- [ ] DFPlayer Mini initializes successfully.
- [ ] Audio files play from the microSD card.
- [ ] An NFC card starts playback.
- [ ] A second NFC tap stops playback and locks the player.
- [ ] Physical play/pause button works.
- [ ] Physical volume button cycles through volume levels.
- [ ] Physical next/back buttons work.
- [ ] Web controls update playback.
- [ ] Volume slider updates the player volume.
- [ ] Track completion advances to the next track.
- [ ] WebSocket status and last-event messages update.
- [ ] The player stops and locks after the final track.

These are recommended tests; they are not a claim that every function has already been verified on hardware.

## 🔐 Security and Reliability Notes

- **Change the default Wi-Fi password** before sharing or deploying the project.
- The current access point uses a password embedded in the firmware. Do not treat this as enterprise-grade security.
- NFC UID authorization is not implemented in the supplied sketch. Add an explicit allowlist if only selected cards should unlock the player.
- The web interface has no application-level authentication in the supplied code. Keep it on a controlled local network.
- Avoid exposing the ESP32 web server directly to the public internet.
- Use a stable power supply and suitable wiring to reduce audio interruptions and unexpected resets.
- Test fade transitions and playback behavior with the exact DFPlayer Mini hardware and library version you use.

## 🚀 Future Improvements

Possible future enhancements include:

- Authorized NFC card registration and UID allowlisting.
- Multiple user profiles or playlists.
- Configurable track names and playlists.
- Persistent volume and playback preferences.
- A dedicated NFC enrollment interface.
- A battery-powered portable version with battery monitoring.
- Improved reconnection and error reporting.
- Additional audio controls and a more detailed playback history.

## 👨‍💻 Project Author

**Sudhev A**

Electronics Engineering | Embedded Systems | ESP32 | IoT | Robotics

GitHub: [sudhev2309-rgb](https://github.com/sudhev2309-rgb)

---

*Built as an embedded systems project combining NFC interaction, standalone audio playback, and a locally hosted web interface.*
