/* Optional station service; never owns control state or configures hand GPIOs. */
#ifndef HAND_NETWORK_H
#define HAND_NETWORK_H
#include <stdbool.h>
/**
 * @brief Starts optional station connectivity without waiting for an access point.
 * @return True if disabled/unconfigured or successfully started; false on setup failure.
 * @note Call once before control loop. Does not erase NVS or log credentials.
 * Networking failures never arm the hand. USB remains independently owned.
 */
bool hand_network_start(void);
#endif /* HAND_NETWORK_H */
