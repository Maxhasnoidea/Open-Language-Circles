# OLC-V1 — Open Language Circles Device Firmware

Firmware for the Open Language Circles wearable device.  
Hardware: **Adafruit Feather nRF52840** + **SH1107 OLED (128×64)** + **DRV2605L haptic motor** + 3 buttons.

---

## What it does

Open Language Circles connects people through language in public spaces. Two or more people form a learning pair — one who wants to learn a language, one who can teach it. The device helps them find each other.

Language is the story this device tells best: a shared tongue is one of the most immediate, human ways two strangers can recognise that they have something to offer each other. The same physical approach — wearables that broadcast a preference and detect a match — can extend to other domains, but language is where it begins.

- **Idle screen** shows your language pair (teaching–learning) so others can recognise your preferences at a glance
- **Search mode** broadcasts your language over Bluetooth and scans for matching nearby devices
- **Match animation** plays when another device with a matching language is detected — two dots converge from the screen edges to the centre, representing the two people moving toward each other
- **Phone distance mode** shows live Bluetooth signal strength to your connected phone as a proximity demo

---

## Hardware

| Component | Part |
|---|---|
| Microcontroller | Adafruit Feather nRF52840 |
| Display | SH1107 OLED 128×64, I2C address `0x3C` |
| Haptic driver | DRV2605L, I2C address `0x5A` |
| Button A | Pin 9 |
| Button B | Pin 6 |
| Button C | Pin 5 |

---

## Button controls

| Button | Action |
|---|---|
| **A** | Toggle search animation (expanding ripple rings) |
| **A** (during search) | Stop search |
| **C** | Start phone distance mode — dots show RSSI distance to connected phone |
| **C** (during phone distance) | Stop phone distance mode |
| **B or C** | Stop any active animation, return to idle |

---

## BLE commands

Connect with the **Bluefruit Connect** app (or any BLE UART terminal) and send:

| Command | Effect |
|---|---|
| `P XX-YY` | Set language preferences — `XX` = language you teach, `YY` = language you learn. Example: `P EN-DE` |
| `M` | Manually start match animation (demo without a second device) |
| `X` | Stop match animation |
| `A` | Toggle search animation |
| `B` | Trigger double-tap vibration |

---

## Language preferences

Set at the top of `OLC-V1.ino`:

```cpp
char LANGUAGE_PREF[3]  = "DE";  // language you teach — shown with circle
char LANGUAGE_LEARN[3] = "EN";  // language you want to learn
```

Or change them live over BLE: `P DE-EN`

The **teaching language always appears with a circle** around it on the idle screen.  
Two devices match when their `LANGUAGE_PREF` codes are identical.

---

## Animation overview

### Idle screen
Language pair centered on the display. Teaching language has a circle.

### Search (Button A)
Expanding ripple rings from the centre — the device is looking for nearby matches.  
Speed controlled by `RIPPLE_SPEED` in the sketch.

### Match animation
Triggered automatically when another OLC device with a matching language is in Bluetooth range.  
Two large dots appear at opposite screen edges and move toward each other as the signal gets stronger.  
When they meet: a short double-click haptic fires and a single ring converges from the screen edge to the centre — the signal for both wearers to look up and find each other.

### Phone distance mode (Button C)
Same two-dot animation, driven by the live RSSI of the connected phone.  
Useful for demos and testing proximity behaviour without a second device.  
RSSI range: **−30 dBm** (touching) → **−100 dBm** (far apart).

### Glow (BLE command C)
Full-screen breathing effect for 3 seconds.

---

## Tunable variables

| Variable | Default | Effect |
|---|---|---|
| `RIPPLE_SPEED` | `0.03` | Speed of search and match-moment ring animations |
| `MATCH_DEMO_SPEED` | `0.015` | Speed of auto-animation when match is triggered manually |
| `MATCH_TIMEOUT` | `5000` ms | How long to wait before auto-stopping match mode if signal disappears |
| `RSSI_POLL_INTERVAL` | `200` ms | How often phone RSSI is read in phone distance mode |

---

## Libraries required

- `Adafruit_SH110X`
- `Adafruit_DRV2605`
- `bluefruit` (Adafruit nRF52 BSP)
- `Wire`

Install via Arduino Board Manager: **Adafruit nRF52** by Adafruit.

---

## BLE device name

`Feather-Haptic` — visible in the Bluefruit Connect app scan list.
