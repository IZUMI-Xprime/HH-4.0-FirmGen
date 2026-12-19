/* Compact versioned NVS blob for five-finger servo endpoint calibration. */
#include "hand_cal_store.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include "nvs.h"
#include "nvs_flash.h"

#define CAL_NVS_NAMESPACE "hand_cal"
#define CAL_NVS_KEY "endpoints"
#define CAL_NVS_MAGIC (0x48483431U)

typedef struct
{
    uint32_t magic;
    float min_deg[HAND_FINGERS];
    float max_deg[HAND_FINGERS];
    float open_deg[HAND_FINGERS];
    float closed_deg[HAND_FINGERS];
    uint8_t open_cal[HAND_FINGERS];
    uint8_t closed_cal[HAND_FINGERS];
} hand_cal_blob_t;

static bool ensure_nvs_ready(void)
{
    esp_err_t err = nvs_flash_init();
    if ((err == ESP_ERR_NVS_NO_FREE_PAGES) || (err == ESP_ERR_NVS_NEW_VERSION_FOUND))
    {
        if (nvs_flash_erase() != ESP_OK)
        {
            return false;
        }
        err = nvs_flash_init();
    }
    return err == ESP_OK;
}

static bool valid_endpoints(float lo, float hi, float open_d, float closed_d)
{
    return isfinite(lo) && isfinite(hi) && isfinite(open_d) && isfinite(closed_d) &&
           (lo >= 0.0F) && (hi <= 180.0F) && (lo < hi) &&
           (open_d >= lo) && (open_d <= hi) &&
           (closed_d >= lo) && (closed_d <= hi) &&
           (fabsf(open_d - closed_d) >= 1.0F);
}

static float clamp_f(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void hand_cal_store_load(hand_core_t *hand)
{
    if ((hand == NULL) || !ensure_nvs_ready())
    {
        return;
    }
    nvs_handle_t handle = 0U;
    if (nvs_open(CAL_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK)
    {
        return;
    }
    hand_cal_blob_t blob;
    size_t length = sizeof(blob);
    const esp_err_t err = nvs_get_blob(handle, CAL_NVS_KEY, &blob, &length);
    nvs_close(handle);
    if ((err != ESP_OK) || (length != sizeof(blob)) || (blob.magic != CAL_NVS_MAGIC))
    {
        return;
    }
    for (uint32_t i = 0U; i < HAND_FINGERS; ++i)
    {
        if (!valid_endpoints(blob.min_deg[i], blob.max_deg[i], blob.open_deg[i], blob.closed_deg[i]))
        {
            continue;
        }
        hand_finger_t *f = &hand->fingers[i];
        f->min_deg = blob.min_deg[i];
        f->max_deg = blob.max_deg[i];
        f->open_deg = blob.open_deg[i];
        f->closed_deg = blob.closed_deg[i];
        f->open_calibrated = blob.open_cal[i] != 0U;
        f->closed_calibrated = blob.closed_cal[i] != 0U;
        f->commanded_deg = clamp_f(f->open_deg, f->min_deg, f->max_deg);
        f->target_deg = f->commanded_deg;
        f->trajectory.position_deg = f->commanded_deg;
        f->trajectory.target_deg = f->commanded_deg;
    }
}

void hand_cal_store_save(const hand_core_t *hand)
{
    if ((hand == NULL) || !ensure_nvs_ready())
    {
        return;
    }
    hand_cal_blob_t blob;
    blob.magic = CAL_NVS_MAGIC;
    for (uint32_t i = 0U; i < HAND_FINGERS; ++i)
    {
        const hand_finger_t *f = &hand->fingers[i];
        blob.min_deg[i] = f->min_deg;
        blob.max_deg[i] = f->max_deg;
        blob.open_deg[i] = f->open_deg;
        blob.closed_deg[i] = f->closed_deg;
        blob.open_cal[i] = f->open_calibrated ? 1U : 0U;
        blob.closed_cal[i] = f->closed_calibrated ? 1U : 0U;
    }
    nvs_handle_t handle = 0U;
    if (nvs_open(CAL_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK)
    {
        return;
    }
    if (nvs_set_blob(handle, CAL_NVS_KEY, &blob, sizeof(blob)) == ESP_OK)
    {
        (void)nvs_commit(handle);
    }
    nvs_close(handle);
}
