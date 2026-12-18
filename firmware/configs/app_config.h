/* Hand carrier pin assignments; GPIO14 is exclusively limit input I5. */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H
#define APP_LED_GPIO (23)
#define APP_LED_ACTIVE_LEVEL (1U)
#define APP_INPUT_COUNT (5U)
#define APP_INPUT_GPIOS {8, 6, 17, 18, 14}
#define APP_SERVO_GPIOS {9, 15, 16, 0, 7}
#define APP_CURRENT_GPIOS {3, 4, 5, 2, 1}
#define APP_CONTROL_PERIOD_MS (10U)
#define APP_DEBOUNCE_MS (20U)
#define APP_TELEMETRY_PERIOD_MS (100U)
#define APP_WIFI_ENABLED (1)
#define APP_TCP_PORT (8765U)
#define APP_TCP_STALL_MS (5000U)
#if __has_include("app_secrets.h")
#include "app_secrets.h"
#else
#define APP_WIFI_SSID ""
#define APP_WIFI_PASSWORD ""
#endif
#endif /* APP_CONFIG_H */
