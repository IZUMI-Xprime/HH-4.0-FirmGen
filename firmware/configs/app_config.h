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
#endif /* APP_CONFIG_H */
