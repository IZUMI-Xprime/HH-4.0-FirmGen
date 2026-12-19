# Firmware overview — completed integration state

Date: 2026-12-18. Target: PCB Cupid Glyph C6 (`ESP32-C6-MINI-1-N4`), ESP-IDF v5.5.
This document replaces earlier interim checkpoints. The firmware now implements
the complete HH 4.0 serial protocol from `E:\HH 4.0\shared\protocol.md`, with
the pin map and safety constraints from the main project documentation.

## Module map

| File | Responsibility |
|---|---|
| `firmware/modules/hand_core.c/.h` | SAFE/relaxed state, debounced presence inputs, auto/manual attachment, per-finger enable/disable/relax, ESTOP latch, overcurrent qualification and isolation, camera watchdog, trajectory target commit. |
| `firmware/modules/hand_motion.c/.h` | Linear, trapezoid, and scurve trajectory generator; rate/acceleration/jerk limits; arrival and limit handling. |
| `firmware/modules/hand_gesture.c/.h` | Gesture path evaluation and admission limits (used by pose playback tests). |
| `firmware/modules/hand_poses.c/.h` | Six immutable built-in poses and eight custom RAM pose slots, validated names and fractions. |
| `firmware/modules/hand_current.c/.h` | Median-3, moving average, EMA current filtering, baseline tracking, deviation/load helpers. |
| `firmware/modules/hand_protocol.c/.h` | Full NDJSON command parser, source/mode arbitration, dispatch, replies, telemetry/config/gesture serialization, calibration and pose commands. |
| `firmware/modules/ndjson_frame.c/.h` | Bounded line collector: 768/769 boundary, CRLF, embedded-NUL rejection, oversized-frame recovery. |
| `firmware/modules/reply_queue.c/.h` | Static four-frame per-transport response FIFO with two reserved safety slots and overflow refusal state. |
| `firmware/platforms/esp32/bringup.c` | Control task loop, 100 Hz stepping, USB-Serial/JTAG NDJSON, telemetry/events, mode/LED handling, ADC and input sampling. |
| `firmware/platforms/esp32/hand_adc.c` | ADC1 oneshot reads and eFuse curve calibration for the five current-sense channels. |
| `firmware/platforms/esp32/hand_pwm.c` | LEDC 50 Hz servo output on GPIO 9/15/16/0/7; timer/channels prepared at startup; relaxed outputs suppress pulses. |
| `firmware/platforms/esp32/hand_tcp.c` | Optional plaintext NDJSON TCP listener on port 8765 with session generations, response queue, and 5 s stalled-send disconnect. |
| `firmware/platforms/esp32/hand_network.c` | Optional Wi-Fi station setup for TCP access. |

`main/main.c` initializes logging and starts `bringup_run`. Compile-time pin
checks live in `main/board_pins.h`. Runtime ESP logging is suppressed, but ROM
and bootloader output is not guaranteed to be NDJSON.

## Current angular configuration

Current `firmware/modules/hand_core.c` defines all five fingers with minimum
140°, maximum 180°, open 180° and closed 140°: a 40° swing. Older motion
observations below are historical and do not establish validation of these
current mechanical limits. The artifact refresh built the existing source only;
no test rerun, flash, or new hardware observation was performed.

## Safety behavior

- Boot and `RESET_FAULT`/reboot state: `SAFE`, all fingers relaxed, no PWM
  pulses. Mode changes do not enable fingers.
- Priority: E-STOP > fault > MANUAL > CAMERA > GESTURE. `DIGITAL_TWIN` allows
  twin-sourced motion only in that mode.
- E-STOP latches and rejects non-emergency commands with `FAULT_ACTIVE` until
  `CLEAR_ESTOP`; `estop_reason` is preserved and published in telemetry.
- Faults come from invalid ADC/input sampling while enabled, PWM errors, or
  overcurrent above the per-finger `max_current`. Overcurrent never raises
  effort; the affected finger is isolated and held while other fingers stay
  usable.
- Limit switches are NO presence checks, not travel stops. S1 Thumb uses L5
  (GPIO14), S2 Index uses L4 (GPIO18), S3 Middle uses L3 (GPIO17), S4 Ring uses
  L2 (GPIO6), and S5 Little uses L1 (GPIO8). A closed switch (LOW) means the
  finger is inserted/connected; an open switch (HIGH) means it is released.
  `limit_triggered` stays false and `limit_direction` stays 0.
- Camera watchdog: 750 ms after the last camera `PING`. In `hold` behavior the
  pending trajectory target is kept so the current move can finish; in `stop`
  behavior every target snaps to the commanded reference (`moving=false`).
  Fingers remain enabled and the event `camera_link_lost` is emitted.
- Open-loop architecture: there is no joint encoder. `commanded_position` and
  `estimated_position` are trajectory references. Current sensing estimates
  load only; `estimated_force_n` stays `null` unless force calibration
  (`n_per_a`, optional `offset_n`) is supplied.
- First `ENABLE` can command the open-angle reference immediately; clear the
  hand and verify power before enabling.

## Protocol coverage

Commands: `PING`, `HELLO`, `GET_STATUS`, `GET_CURRENT`, `GET_CONFIG`,
`LIST_GESTURES`, `EMERGENCY_STOP`/`ESTOP`, `CLEAR_ESTOP`, `SET_MODE`,
`SET_FINGER_MODE`, `SET_FINGER_SELECTION`, `RESCAN_FINGERS`,
`SET_PROFILE`, `SET_GRIP_PROFILE`, `SET_SPEED`, `ENABLE`, `SET_POSITION`,
`JOG`, `SET_POSITIONS`, `OPEN`, `CLOSE`, `LOAD_POSE`, `PLAY_GESTURE`,
`CALIBRATE`, `SAVE_POSE`, `DELETE_POSE`, `RESET_FAULT`, `STOP`, `DISABLE`,
`RELAX`.

- Modes: `SAFE`, `MANUAL`, `CAMERA`, `GESTURE`, `DIGITAL_TWIN`, `CALIBRATION`.
- Sources: `manual`, `camera`, `gesture`, `twin` (validated per command/mode;
  ESTOP is accepted defensively).
- Grip profiles: `gentle` (0.55× max current), `normal` (1.0×), `firm` (1.10×),
  applied per finger via `SET_GRIP_PROFILE` and reflected in telemetry and
  current warning/fault thresholds.
- Motion profiles: `trapezoid` (default), `linear`, `scurve`; optional
  per-finger `accel`/`jerk` overrides on `SET_SPEED`.
- Gesture playback uses ordinary rate-limited trajectories and completes no
  earlier than 700 ms; it does not use a fixed 700 ms override that would
  reject normal gestures. Mode changes, STOP/ESTOP/faults cancel playback.
- Calibration is RAM-only and clears on power cycle: open/closed presets,
  limits (`min`/`max`), current baseline, and force calibration. Built-in poses
  are immutable; custom poses occupy eight RAM slots.
- Reply shapes include `ok`, `command`, `message`, `value`, `mode`,
  `controller_ready: true`; errors include `code` and `message`.

## Telemetry and events

100 ms NDJSON telemetry includes: firmware/board/MCU identity, `simulated:
false`, `controller_ready: true`, mode, estop flag and reason, camera link
state, active gesture, attached/configured counts, selection mode, and per
finger: id, name, pins, configured/attached/selected/available/enabled/relaxed,
fault/fault_code, calibration flags and status, raw/filtered ADC, shunt
voltage, sample age/validity, current, baseline/peak/deviation/load, max
current by grip profile, motion profile, speed/accel/jerk, angle limits,
open/closed presets, position feedback source, estimated/commanded/target
positions, limit input/trigger/direction, contact/overcurrent warnings, force
estimate/calibration state, and grip profile.

A line is about 6.1 KiB at full state; at 10 Hz over native USB-Serial/JTAG
this is fine, and the live capture showed 0 malformed NDJSON lines once the
host synchronized to a frame boundary. Bounded state-change events cover
estop/clear, camera loss/restore, mode changes, gesture start/finish/cancel,
presence, faults, warnings, contacts, limits, and queue overflow. A 16-entry
ring with oldest-drop accounting absorbs backpressure; this is bounded, not
lossless under unbounded host stall.

TCP on port 8765 is plaintext, unauthenticated, single-client, and resets into
conservative whole-hand stop on session loss after any TCP request. Use only
an isolated trusted LAN.

## Verification performed

Host suites (GCC, `-std=c11 -Wall -Wextra -Werror`, ESP-IDF cJSON):
1. `test_hand_tcp` — partial/EAGAIN sends, disconnect/reconnect, stale replies,
   stall/abort, reply reserve/reset.
2. `test_ndjson_frame` — 768/769 boundary, invalid NUL, CRLF, recovery, empty line.
3. `test_hand_gesture` — admission velocity/acceleration/jerk, invalid inputs,
   zero move, endpoints, midpoint, monotonicity.
4. `test_hand_core` — SAFE, debounce wrap/boundary, target validation, fault
   119/120 ms, isolation, ESTOP, camera hold/stop 750/751 ms, relaxed target rejection.
5. `test_hand_protocol` — full command matrix, calibration shapes, gestures,
   scopes, camera keepalive, events, selection/rescan, pose library.

All five passed. Target build passed: `my_firmware.bin` = `0xd12f0` bytes,
18% free in the 1 MB app partition, bootloader 56% free.

Live hardware check (`COM8`, 115200 8N1, ESP32-C6 native USB-Serial/JTAG,
flashed with `idf.py -p COM8 flash`, hash verified):
- Boot telemetry: `SAFE`, `estop=false`, `controller_ready=true`,
  `simulated=false`, five configured fingers, presence inputs mapped S1=L5 ..
  S5=L1 (`input_gpio` = 14, 18, 17, 6, 8).
- Broad protocol pass (35/39 in the first run were test-order artifacts; the
  repeated focused run passed 23/23): HELLO, PING, GET_STATUS, GET_CONFIG,
  LIST_GESTURES, all six modes, scurve/trapezoid profiles, SET_SPEED with
  accel/jerk, manual finger selection/rescan, grip profile scaling telemetry
  (`firm`, `max_current=0.665` A), calibration set_open/set_closed/set_limits
  (valid and excluded-open rejection)/force set and clear, calibrated telemetry,
  pose save/list/delete and built-in rejection, JOG while disabled rejected,
  SET_POSITION out-of-range rejected, ESTOP -> `FAULT_ACTIVE` on mode change ->
  CLEAR_ESTOP, STOP/DISABLE/RELAX scopes, and final SAFE/RELAX state.
- Single-finger motion on Index: ENABLE, JOG −2° completed with commanded
  position change and no fault; SET_POSITION 100 showed `moving=true`,
  `target_position=100`, and commanded position progressing; STOP held and kept
  enabled; RELAX suppressed pulses. Clean NDJSON stream: 119 lines, 0 bad,
  max line 6169 bytes.
- Test-created RAM calibration and pose were deleted/cleared; board left in
  SAFE with fingers relaxed (RAM calibration resets on reboot).

Not verified:
- Physical five-finger open/closed angles, idle/movement current baselines,
  grip force, and load/thermal tests on a bench supply.
- Camera-vision tracking and TCP over a real Wi-Fi network.
- Boot bytes before application initialization are not claimed to be pure NDJSON.
- Dashboard/frontend integration against this live firmware was not run in the
  main project; request shapes were matched to the protocol and sim/backend
  source.

## Remaining bench tasks

1. Bench-calibrate open/closed presets, angular limits, idle current baseline,
   and current thresholds per finger with a 5 V servo supply and current limit.
2. Verify that each NO presence switch closes (LOW) on finger insertion and
   opens (HIGH) on release for all five wrist connectors.
3. If force values are needed, apply a known force calibration using a scale
   and record `n_per_a`/`offset_n`; until then force remains `null`.
4. Validate multi-finger poses/gestures and camera watchdog on hardware, and
   test TCP with configured credentials on an isolated LAN.
