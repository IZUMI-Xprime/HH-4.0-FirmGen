/* ESP-IDF entry point; delegates hand-PCB bring-up to the platform adapter. */
#include "bringup.h"

/**
 * @brief Starts the hand-PCB diagnostic loop once in ESP-IDF main task context.
 * @note Does not return during normal operation; no servo control is started.
 */
void app_main(void)
{
    bringup_run();
}
