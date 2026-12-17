/* ESP-IDF ADC1 ownership for five carrier current channels. */
#ifndef HAND_ADC_H
#define HAND_ADC_H
#include <stdbool.h>
#include <stdint.h>
/**
 * @brief Initializes ADC1, curve-fitting calibration and current-pad pull-downs once.
 * @return True when all channels/calibrations are ready; false on any SDK failure.
 * @note Task context only, single owner. On failure resources already created
 * remain reserved; repeated calls return the stored result without reallocating.
 */
bool hand_adc_init(void);
/**
 * @brief Reads four calibrated samples and applies the channel's current filter.
 * @param[in] index Finger index 0..4.
 * @param[out] raw_adc Reconstructed averaged 12-bit ADC count.
 * @param[out] current_a Filtered amperes using zero offset/unit gain defaults.
 * @return False on invalid arguments, absent calibration or SDK/filter failure.
 * @pre hand_adc_init succeeded. Outputs change only on success.
 * @note Synchronous task-context ADC reads; no heap allocation in this API.
 */
bool hand_adc_sample(uint32_t index, uint16_t *raw_adc, float *current_a);
#endif /* HAND_ADC_H */
