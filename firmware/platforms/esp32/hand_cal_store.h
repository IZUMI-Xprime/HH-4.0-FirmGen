/* NVS persistence for calibrated servo endpoints across ESP32 reboots. */
#ifndef HAND_CAL_STORE_H
#define HAND_CAL_STORE_H
#include "hand_core.h"

/** @brief Loads saved min/max/open/closed endpoints from NVS into RAM state. */
void hand_cal_store_load(hand_core_t *hand);

/** @brief Saves all five fingers' min/max/open/closed endpoints to NVS. */
void hand_cal_store_save(const hand_core_t *hand);

#endif /* HAND_CAL_STORE_H */
