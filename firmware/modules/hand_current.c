/* Shunt current conversion and median-3, moving-average-4, EMA filtering. */
#include "hand_current.h"
#include <math.h>
#include <stddef.h>

static const float SHUNT_RESISTANCE_OHM = 0.56583124F;
static const float ADC_FULL_SCALE_MV = 1900.0F;
static const float ADC_MAX_COUNT = 4095.0F;
static const float EMA_ALPHA = 0.35F;

bool hand_current_sample(hand_current_filter_t *filter, const int samples_mv[4],
                         float offset_v, float gain, uint16_t *raw_adc, float *current_a)
{
    if ((filter == NULL) || (samples_mv == NULL) || (raw_adc == NULL) ||
        (current_a == NULL) || !isfinite(offset_v) || !isfinite(gain) || (gain <= 0.0F))
    {
        return false;
    }
    float sum_mv = 0.0F;
    for (uint32_t index = 0U; index < 4U; ++index)
    {
        if ((samples_mv[index] < 0) || (samples_mv[index] > 1900))
        {
            return false;
        }
        sum_mv += (float)samples_mv[index];
    }
    const float average_mv = sum_mv / 4.0F;
    const float raw = average_mv / ADC_FULL_SCALE_MV * ADC_MAX_COUNT;
    const float amperes = fmaxf(0.0F, (average_mv / 1000.0F - offset_v) /
                               (SHUNT_RESISTANCE_OHM * gain));
    if (!isfinite(amperes))
    {
        return false;
    }
    filter->median_history[filter->median_index] = amperes;
    filter->median_index = (filter->median_index + 1U) % 3U;
    if (filter->median_count < 3U)
    {
        ++filter->median_count;
    }
    float ordered[3];
    for (uint32_t index = 0U; index < filter->median_count; ++index)
    {
        ordered[index] = filter->median_history[index];
        for (uint32_t cursor = index; cursor > 0U; --cursor)
        {
            if (ordered[cursor] < ordered[cursor - 1U])
            {
                const float swap = ordered[cursor];
                ordered[cursor] = ordered[cursor - 1U];
                ordered[cursor - 1U] = swap;
            }
        }
    }
    filter->average_history[filter->average_index] = ordered[filter->median_count / 2U];
    filter->average_index = (filter->average_index + 1U) % 4U;
    if (filter->average_count < 4U)
    {
        ++filter->average_count;
    }
    float sum_a = 0.0F;
    for (uint32_t index = 0U; index < filter->average_count; ++index)
    {
        sum_a += filter->average_history[index];
    }
    const float average_a = sum_a / (float)filter->average_count;
    filter->filtered_a = filter->has_filtered ?
        filter->filtered_a + EMA_ALPHA * (average_a - filter->filtered_a) : average_a;
    filter->has_filtered = true;
    *raw_adc = (uint16_t)raw;
    *current_a = filter->filtered_a;
    return true;
}
