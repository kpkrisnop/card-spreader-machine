# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

Card Spreader Machine R2 is a physical automated card-dealing machine with two software components:

1. **ESP32 firmware** (`Code/card_machine_r2/`) — controls the hardware
2. **Web UI** (`main_website/`) — browser-based game scoreboard and machine controller

## Firmware

### Deploying

Use the `/arduino-deploy` skill to compile and upload firmware. The main sketch is `Code/card_machine_r2/card_machine_r2.ino`.

For quick iteration on isolated subsystems, use the test sketches in `Code/` (e.g., `motor_test`, `oled_display`, `websocket_senddata_test`).

### Required Libraries (Arduino Library Manager)

- `WebSocketsServer` (by Links2004)
- `WiFiManager` (by tzapu)
- `Adafruit_SSD1306` + `Adafruit_GFX`

### Pin Assignments (ESP32)

| Signal | Pin |
|---|---|
| Motor A PWM | 32 |
| Motor A IN1/IN2 | 25 / 33 |
| Motor B PWM | 14 |
| Motor B IN1/IN2 | 26 / 27 |
| Motor C EN | 13 |
| Motor A Encoder A/B | 16 / 17 |
| Motor B Encoder A/B | 18 / 19 |
| Battery ADC | 34 |

**Motor roles:** Motor A = card shooter arm, Motor B = turntable (position-controlled), Motor C = card feeder enable pin.

### WiFi Setup

On first boot, the ESP32 broadcasts an AP named `card_machine` (password: `password`). Connect to configure the network via WiFiManager's captive portal. Credentials are stored in flash; to reset call `wm.resetSettings()` (uncomment the line in `setup()`).

### Machine Code

The OLED shows a 4–5 digit "machine code" derived from the last two octets of the ESP32's local IP (e.g., IP `192.168.1.42` → code `142`). Enter this in the web UI to connect.

### WebSocket Protocol

The machine runs a WebSocket server on **port 81**. All messages are plain text.

**Web → Machine command (CSV, 10 values):**
```
activation, cardNum, direction, playerTurn, Kp*1000, Ki*1000, Kd*1000, initOffset, startSpeed, gameType
```
- `activation`: `1` to deal, `0` for parameter update only
- `direction`: `1` (CW) or `-1` (CCW)
- `playerTurn`: `0–3` (player index relative to machine position)
- PID values are sent as integers × 1000 (e.g., Kp=0.2 → send `200`)
- `gameType`: `1` = duffy, `2` = heartbeat

**Machine → Web messages:**
- `Connected` on WebSocket open
- `bat <analogValue>` every ~60 seconds (12-bit ADC; use `calBatt()` in `machine.js` to convert to %)
- Deal log strings during and after dealing (duration, per-card delta positions)

### PID Tuning

Motor B uses a positional PID loop to keep the turntable aligned so each card lands on the correct player. Default values: Kp=0.2, Ki=0.02, Kd=0.5. `WHOLE_REV = 1159` encoder ticks per full turntable revolution. PID tuning graphs are in `Image/`.

## Web UI (`main_website/`)

### Running Locally

Open `main_website/index.html` with VS Code Live Server (configured on port **5501**). There is no build step — plain HTML/CSS/JS.

### Architecture

Scripts load in this order (all `defer`):
1. `scripts/index.js` — round/score state, `continueButton` logic, score display helpers
2. `scripts/header.js` — new-game wizard, end-game screen, `machineDirection` global
3. `scripts/machine.js` — WebSocket connection, deal command, `updateParam()` auto-aim logic
4. `scripts/error.js` — `showError(index)` toast system (indexes 0–5 map to error messages in HTML)

CSS is split across `styles/`: `general.css`, `header.css`, `section.css`, `modal.css`, `error.css`.

### Key Globals (shared across scripts)

- `gameState` (index.js) — `true` once a game is started
- `machineDirection` (header.js) — player index (0–3) indicating which seat the machine faces; persisted in `localStorage`
- `playerScores`, `playerNames`, `scoreChanges` (index.js) — live game data
- `socket`, `conState` (machine.js) — WebSocket connection state

### Machine Code → IP Resolution (machine.js)

A 4-digit code maps to `192.168.X.Y` (first digit = X, rest = Y); a 5-digit code splits as first 2 digits = X, rest = Y. The code is persisted in `localStorage`.

### Auto-Aim (`updateParam` in machine.js)

After each round's scores are submitted, `updateParam()` determines the player with the highest round score (tiebroken by cumulative score) and sets them as the next dealer. It also picks the spin direction toward the neighbor with the lower cumulative score. This drives the `direction` and `turn` inputs automatically before the next deal.

## Physical Files

- `Acrylic Parts/` — laser-cut enclosure designs (`.ai`, `.dxf`, `.cdr`)
- `Custom Sign/` — custom arrow sign (Illustrator)
- `Image/` — PID tuning graphs, logo assets
- `test_website/` — earlier prototype UI (superseded by `main_website/`)
