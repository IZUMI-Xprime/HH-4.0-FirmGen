# HH 4.0 ESP-IDF hand carrier firmware

FirmGen ESP-IDF v5.5 port of the HH 4.0 five-finger hand controller for the
PCB Cupid Glyph C6 (`ESP32-C6-MINI-1-N4`, 4 MB flash, native USB-Serial/JTAG).
The firmware implements the protocol in `E:\HH 4.0\shared\protocol.md` and the
pin map in `E:\HH 4.0\docs\hardware_mapping.md`.

## Build and flash

```bash
idf.py build
idf.py -p COM8 flash
idf.py -p COM8 monitor
```

The build uses the installed ESP-IDF v5.5 tree at
`E:\FIRMGEN\Prerequisites\06_ESP-IDF\esp-idf-release-v5.5`. The target build
produces `build/my_firmware.bin` (about `0xd1160` bytes, 18% app partition free).

## Host tests

```powershell
$env:IDF_PATH = 'E:\FIRMGEN\Prerequisites\06_ESP-IDF\esp-idf-release-v5.5'
./firmware/tests/unit/run_host_tests.ps1
```

The script compiles the portable modules with host GCC/Clang and the ESP-IDF
cJSON sources using `-std=c11 -Wall -Wextra -Werror`. It runs five suites:
NDJSON framing, gesture admission, safety core, platform TCP queue, and the
protocol command matrix.

## Hardware map

| Function | Pins |
|---|---|
| Servo PWM `Servo_1..5` | GPIO 9, 15, 16, 0, 7 (50 Hz LEDC, 500–2500 µs) |
| Current sense `CS_1..5` | ADC1 GPIO 3, 4, 5, 2, 1 |
| Presence inputs `S1..S5` | S1=L5/GPIO14, S2=L4/GPIO18, S3=L3/GPIO17, S4=L2/GPIO6, S5=L1/GPIO8 (NO switches, active-low, pull-ups) |
| Status LED | GPIO 23 (active-high, initialized OFF) |

No I2C and no UART0 are used. GPIO14 is input `I5` (S1 Thumb), not the LED.
The limit switches are presence checks only: an NO switch closes (LOW) when the
finger is inserted and opens (HIGH) when it is released. The inputs do not act
as travel stops and do not block motion.

## Current finger travel configuration

All five fingers use **140–180° limits**, a **40° swing**, with **open = 180°**
and **closed = 140°**, as defined by the current `hand_core.c` defaults.
Presence-only NO switches use S1–S5 → L5–L1 → GPIO14/18/17/6/8.
Closed/LOW means inserted; open/HIGH means released. They are not travel stops.

## Implemented behavior

- **Safety:** boot and reset into `SAFE` with all fingers relaxed. Priority is
  E-STOP > hardware fault > MANUAL > CAMERA > GESTURE. E-STOP latches and must
  be cleared explicitly. Overcurrent never increases effort; each finger is
  isolated on fault. No force claims are made without a user-supplied
  calibration.
- **Motion:** open-loop linear, trapezoid, and scurve trajectories with
  per-finger speed, acceleration, jerk, angle limits, open/closed presets, and
  grip profiles (`gentle`, `normal`, `firm`). `commanded_position` and
  `estimated_position` are trajectory references, not measured angles.
- **Protocol:** PING (camera keepalive), HELLO, GET_STATUS, GET_CURRENT,
  GET_CONFIG, LIST_GESTURES, ESTOP, CLEAR_ESTOP, SET_MODE, per-finger mode,
  selection and rescan, SET_PROFILE, SET_GRIP_PROFILE, SET_SPEED, ENABLE,
  SET_POSITION, JOG, SET_POSITIONS, OPEN, CLOSE, LOAD_POSE, PLAY_GESTURE,
  CALIBRATE, SAVE_POSE, DELETE_POSE, RESET_FAULT, STOP, DISABLE, RELAX.
- **Calibration:** RAM-only, reset on power cycle. Supports open/closed
  presets, mechanical limits, current baseline, force `n_per_a` and `offset_n`,
  and clearing force calibration. `estimated_force_n` is published only after
  force calibration.
- **Camera watchdog:** 750 ms timeout after `PING`; `hold` keeps the current
  target reference for trajectory completion, `stop` snaps targets to the
  commanded reference. Fingers stay enabled.
- **Telemetry and events:** 100 ms NDJSON telemetry with per-finger pins,
  current, ADC/filter fields, calibration, motion, faults, grip profile, force,
  selection state, and bounded state-change events. Telemetry lines are about
  6.1 KiB each at 115200 8N1 USB-Serial/JTAG.
- **Transport:** USB-Serial/JTAG NDJSON (primary) and optional Wi-Fi station
  TCP listener on port 8765. TCP is plaintext and unauthenticated; use only an
  isolated trusted LAN. `APP_WIFI_ENABLED=0` disables Wi-Fi if credentials are
  not configured. See `firmware/configs/app_secrets.example.h`.
- **Response queue:** each transport has a four-frame FIFO with two reserved
  slots for safety replies. Congested normal requests get `BUSY` with the
  original ID without side effects; reserve exhaustion latches E-STOP and
  reports `QUEUE_OVERFLOW`.

## Verification state (2026-12-18)

- Host: all five suites pass with GCC, `-Wall -Wextra -Werror`.
- Target: ESP-IDF v5.5 ESP32-C6 build passes; image flashed on `COM8`.
- Live USB (`COM8`, 115200 8N1): clean NDJSON stream, HELLO/PING/GET_STATUS/
  GET_CONFIG/LIST_GESTURES, mode switches, profiles, speed, finger
  selection/rescan, grip profile telemetry, pose save/list/delete, calibration
  actions, ESTOP/CLEAR_ESTOP, and single-finger Index enable/JOG/SET_POSITION/
  STOP/RELAX all passed against the flashed firmware. Observed commanded
  position moved on the Index trajectory with no fault.
- Not physically verified: full five-finger mechanical range/current/load/force
  calibration, servo power thermal test, camera-vision closed-loop behavior,
  TCP on a live Wi-Fi network, and boot bytes before the application starts
  (ROM/bootloader output is not claimed to be NDJSON).
- Open-loop hardware has no position feedback. Treat movement as unverified
  against a real mechanical load until bench calibration. On first `ENABLE`
  a finger may move immediately to its open-angle reference.

Configuration is in `firmware/configs/app_config.h`. Hardware bring-up is in
`firmware/platforms/esp32/bringup.c`; the entry point is `main/main.c`.
Sources in `sources/*.pdf` describe the older Arduino implementation; their
test results do not verify this ESP-IDF port. The main project at
`E:\HH 4.0` and its dashboard/vision/twin sources were not modified.
