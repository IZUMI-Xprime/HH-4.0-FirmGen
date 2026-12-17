# HH 4.0 ESP-IDF hand carrier firmware

## Important deployment warning
The source GPIO14 diagnostic has been removed and a carrier-safe idle image builds successfully. **It has not been flashed: the board still contains the previous GPIO14 blink diagnostic. Keep the carrier disconnected.**

## Interim source behavior
- GPIO14/I5 and GPIO8/6/17/18: inputs with pull-up.
- Servo GPIO9/15/16/0/7: floating inputs; no PWM or user-button mapping.
- External status GPIO23: active-high, initialized OFF.
- Native USB-Serial/JTAG configuration preserved; no UART0 or I2C initialization.
- Application log level set to NONE; prior telemetry startup removed.
- Fixed carrier pin-map compile-time collision check included.

This is **not a complete controller**. The latest source now connects open-loop linear/trapezoid trajectories to LEDC and accepts MANUAL/CAMERA mode, global ENABLE, absolute single/multi targets, OPEN/CLOSE and grip scaling. It retains SAFE/relaxed boot and current/input prerequisites. First ENABLE may move a servo immediately to its initial open-angle reference. USB status remains partial and reports `controller_ready:false`. The source now includes six built-in poses plus eight custom RAM slots, LIST_GESTURES/SAVE_POSE/DELETE_POSE/LOAD_POSE, CALIBRATION mode with open/closed/limits/current-baseline/force-coefficient operations, SET_SPEED and JOG. GESTURE/DIGITAL_TWIN modes, pose playback and intermediate GET_CONFIG are now connected. Playback follows configured motion limits and lasts at least 700 ms, not yet the specified fixed 700 ms. Fixed-duration playback, full schema/events, complete mode/source/per-finger commands, boot log suppression and no-allocation first attachment remain outstanding. Host behavior tests and dashboard request-shape compatibility checks are still owed. No host tests or hardware validation have run. The latest target build passed; nothing was flashed. **Keep carrier/servo power disconnected pending reviewed deployment.** See the overview for the full checkpoint and gaps.

Configuration: `firmware/configs/app_config.h`. Hardware initialization: `firmware/platforms/esp32/bringup.c`. Entry point: `main/main.c`. References: `sources/HANDOVER.pdf`, `sources/README.pdf`, `sources/hardware_mapping.pdf`. Those references describe an older Arduino implementation; their test results do not verify this ESP-IDF port.

Build using the IDE ESP-IDF build action. Flashing requires separate approval. Historical host transport is COM8, native USB-Serial/JTAG at 115200 8N1; actual port must be checked when deploying. No Python, dashboard, CV or digital-twin source has been changed.
