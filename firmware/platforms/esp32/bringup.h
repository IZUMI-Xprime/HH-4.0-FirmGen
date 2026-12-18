/* Carrier-safe idle entry, pending integration of the hand control service. */
#ifndef BRINGUP_H
#define BRINGUP_H
/**
 * @brief Initializes carrier input-only servo pads, pulled-up presence inputs and LED OFF.
 * @pre Called once in task context before other peripheral initialization.
 * @note Returns after initialization or GPIO failure. Emits no plain-text logs,
 * starts no telemetry and creates no PWM. This is not a hand controller.
 */
void bringup_run(void);
#endif /* BRINGUP_H */
