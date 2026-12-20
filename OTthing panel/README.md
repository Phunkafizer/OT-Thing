# OTthing Panel – HTTP API Remote Control

Firmware for round 240×240 ESP32-S3 rotary touch displays acting as a wireless HTTP API remote control for **OTThing**.

## Supported Hardware Targets

| Environment | Hardware | Display / Touch | Extras |
|---|---|---|---|
| `crowpanel_128` | **Elecrow CrowPanel 1.28" Rotary Display** | GC9A01 240×240 / CST816D | 8 MB PSRAM, 5× WS2812 ambient LEDs (flame chase speeds up with boiler modulation) |
| `m5stack_dial` | **M5Stack Dial** (StampS3) | GC9A01 240×240 / FT3267 | Piezo buzzer click feedback, battery power-hold |

## Screens & Features

- **Thermostat (HC1 / HC2)**: 270° temperature arc, rotary knob setpoint adjustment in 0.5 °C steps (debounced `/set?roomSetpoint1=...`), available room actual and/or outside temperature, flame/fault icons, tappable `HC1`/`HC2` circuit badge and `AUTO` / `HEAT` / `OFF` mode pill. If neither temperature is available, `No temp data` is shown.
- **Hot Water (DHW)**: Rotary setpoint adjustment (`30–65 °C`), tank actual temperature and mode toggle.
- **Boiler Status**: Modulation ring (`0–100 %`), Flow, Return, Pressure, and status pills (`FLM`, `HEAT`, `DHW`/`ERR!`).
- **Metrics (Dynamic)**: Scroll with the rotary knob (or tap top/bottom) through all live values reported by your boiler and OTThing — DHW flow rate, exhaust/heat-exchanger temperatures, flame current & duty/cycle stats, boiler/supply/exhaust fan RPM, ventilation/CO2/humidity, operating hours, burner/pump starts, plus dynamic 1-Wire and BLE sensors. Only fields actually present in `/status` are shown.
- **Quick Actions**: Turbo boost (`+5 °C` for 30 min), heating circuit switch (`HC1`/`HC2`), summer mode (`ON`/`OFF`), heating mode cycle.
- **System Info**: Target name, Panel IP, OTThing target host, API/FW status, and Setup AP hint.
- **Web Setup Portal**: On first boot (or after holding the button for 4 s), the AP **`OTthing-Panel`** opens at `http://192.168.4.1`. On your home network, the portal is also reachable at `http://otthing-panel.local`.
- **OTThing Auth**: Optional OTThing UI password is automatically authenticated via `/auth/login` (`OTSESSID` cookie).

## Controls

- **Rotate**: Adjust setpoint (Thermostat / Hot Water), scroll metrics (Metrics), select action (Quick Actions), or switch screen (Boiler / Info).
- **Short press**: Next screen (or execute selected action on Quick Actions).
- **Swipe left / right**: Switch screen.
- **Tap**: Tap bottom mode pill to cycle `AUTO`/`HEAT`/`OFF`, tap `HC1`/`HC2` badge to switch circuit, tap top/bottom on Metrics to step, or tap any Quick Action row directly.
- **Long press (4 s)**: Enter / exit Setup AP.

## Build & Flash (PlatformIO)

```bash
cd "OTthing panel"

# Elecrow CrowPanel 1.28"
pio run -e crowpanel_128
pio run -e crowpanel_128 -t upload

# M5Stack Dial
pio run -e m5stack_dial
pio run -e m5stack_dial -t upload
```

## OTThing HTTP API Endpoints Used

- `GET /status` – Status polling (every 3 s on Core 0)
- `GET /set?<key>=<value>` – Setpoints & modes (`roomSetpoint1/2`, `chMode1/2`, `dhwSetTemp`, `dhwMode`, `turboShift1/2`, `turboDuration1/2`, `summerMode`)
- `POST /auth/login` – Optional session login when OTThing UI auth is enabled
