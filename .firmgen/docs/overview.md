<!-- FirmGen source overview v1 -->
# my firmware

Source-based overview for the generated esp32 firmware. This page records the current source structure and statically identified interfaces. Building the firmware or generating this report does not establish runtime correctness.

Target: `esp32c6`.

Application entry source: `main/main.c`.

## Modules and runtime entry points

- `components/firmgen_telemetry` — components/firmgen_telemetry (module, 2 source/header files).
- `components/firmgen_telemetry/include` — components/firmgen_telemetry/include (module, 2 source/header files).
- `configs` — configs (configuration, 3 source/header files).
- `main` — main (entrypoint, 2 source/header files).
- `modules` — modules (module, 16 source/header files).
- `platforms/esp32` — platforms/esp32 (platform, 10 source/header files).
- Runtime entry `monitor_task` — fg_proto in `components/firmgen_telemetry/firmgen_proto_monitor.c:588`.
- Runtime entry `telemetry_task` — fg_telemetry in `components/firmgen_telemetry/firmgen_telemetry.c:411`.
- Runtime entry `hand_network_reconnect` — hand_network in `firmware/platforms/esp32/hand_network.c:127`.

## Pins and interfaces found in source

- wifi_manager — `firmware/configs/app_config.h`.
- mqtt_client — `components/firmgen_telemetry/firmgen_proto_monitor.c`.
- i2c_device — `components/firmgen_telemetry/firmgen_proto_monitor.c`.
- uart_device — `components/firmgen_telemetry/firmgen_proto_monitor.c`.
- adc_reader — `firmware/platforms/esp32/bringup.c`.
- storage_manager — `firmware/platforms/esp32/hand_network.c`.
- event_handler — `firmware/platforms/esp32/hand_network.c`.
- pwm_output — `firmware/platforms/esp32/hand_pwm.c`.

This is a static inventory, not verified wiring. Check the Firmware Topology panel and board wiring for unresolved connections.

## Build, flash, and documentation

Open this project in FirmGen and select its configured board/toolchain. Use **Build** to compile, **Flash** to program the connected board, and **Monitor** to inspect UART output. Debug/Production telemetry switching rebuilds and reflashes the firmware.

The API report is in `api/html/index.html` beside this overview. Review application behavior on hardware separately. Expand this overview with intended behavior, operating instructions, and validation evidence as these become available.

## Analyzed source inventory

- `CMakeLists.txt`
- `components/firmgen_telemetry/firmgen_proto_monitor.c`
- `components/firmgen_telemetry/firmgen_telemetry.c`
- `components/firmgen_telemetry/include/firmgen_proto_monitor.h`
- `components/firmgen_telemetry/include/firmgen_telemetry.h`
- `firmware/configs/app_config.h`
- `firmware/configs/app_secrets.example.h`
- `firmware/configs/app_secrets.h`
- `firmware/modules/hand_core.c`
- `firmware/modules/hand_core.h`
- `firmware/modules/hand_current.c`
- `firmware/modules/hand_current.h`
- `firmware/modules/hand_gesture.c`
- `firmware/modules/hand_gesture.h`
- `firmware/modules/hand_motion.c`
- `firmware/modules/hand_motion.h`
- `firmware/modules/hand_poses.c`
- `firmware/modules/hand_poses.h`
- `firmware/modules/hand_protocol.c`
- `firmware/modules/hand_protocol.h`
- `firmware/modules/ndjson_frame.c`
- `firmware/modules/ndjson_frame.h`
- `firmware/modules/reply_queue.c`
- `firmware/modules/reply_queue.h`
- `firmware/platforms/esp32/bringup.c`
- `firmware/platforms/esp32/bringup.h`
- `firmware/platforms/esp32/hand_adc.c`
- `firmware/platforms/esp32/hand_adc.h`
- `firmware/platforms/esp32/hand_network.c`
- `firmware/platforms/esp32/hand_network.h`
- `firmware/platforms/esp32/hand_pwm.c`
- `firmware/platforms/esp32/hand_pwm.h`
- `firmware/platforms/esp32/hand_tcp.c`
- `firmware/platforms/esp32/hand_tcp.h`
- `main/CMakeLists.txt`
- `main/board_pins.h`
- `main/firmgen_sources.cmake`
- `main/main.c`
- `sdkconfig`
- `sdkconfig.defaults`
