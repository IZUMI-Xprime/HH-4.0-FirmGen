/* Portable calibrated-voltage current conversion and bounded filter history. */
#ifndef HAND_CURRENT_H
#define HAND_CURRENT_H
#include <stdbool.h>
#include <stdint.h>
typedef struct
{
    float median_history[3];
    float average_history[4];
    float filtered_a;
    uint32_t median_count, average_count, median_index, average_index;
    bool has_filtered;
} hand_current_filter_t;
/**
 * @brief Converts four calibrated millivolt samples and advances median/MA/EMA filters.
 * @param[in,out] filter Zero-initialized, single-owner filter history.
 * @param[in] samples_mv Borrowed four calibrated ADC samples in millivolts, 0..1900.
 * @param[in] offset_v Finite voltage offset in volts.
 * @param[in] gain Finite strictly positive shunt calibration gain.
 * @param[out] raw_adc Reconstructed averaged 12-bit count, 0..4095.
 * @param[out] current_a Filtered nonnegative amperes.
 * @return True on success; false on invalid pointer, calibration or sample range.
 * @note Outputs/history remain unchanged on validation failure. No allocation or I/O.
 */
bool hand_current_sample(hand_current_filter_t *filter, const int samples_mv[4],
                         float offset_v, float gain, uint16_t *raw_adc, float *current_a);
#endif /* HAND_CURRENT_H */
