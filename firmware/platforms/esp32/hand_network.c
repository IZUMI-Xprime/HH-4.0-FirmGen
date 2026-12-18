/* Optional Wi-Fi station lifecycle; retries in a dedicated low-priority task. */
#include "hand_network.h"
#include "hand_tcp.h"
#include "esp_timer.h"
#include <string.h>
#include <stdint.h>
#include "app_config.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_random.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

static StaticEventGroup_t network_events_storage;
static EventGroupHandle_t network_events;
static StaticTask_t reconnect_task_storage;
static StackType_t reconnect_stack[2048];
static bool attempted;
static bool started;
#define NETWORK_CONNECTED (1U)

/* Event-group synchronization transfers connection status to the retry owner. */
static void hand_network_event(void *argument, esp_event_base_t base, int32_t id, void *data)
{
    (void)argument;
    (void)data;
    if ((base == IP_EVENT) && (id == IP_EVENT_STA_GOT_IP))
    {
        (void)xEventGroupSetBits(network_events, NETWORK_CONNECTED);
    }
    else if ((base == WIFI_EVENT) && (id == WIFI_EVENT_STA_DISCONNECTED))
    {
        (void)xEventGroupClearBits(network_events, NETWORK_CONNECTED);
    }
}

/* Retry failures are bounded in frequency, not in total lifetime; no control ownership. */
static void hand_network_reconnect(void *argument)
{
    (void)argument;
    uint32_t delay_ms = 1000U;
    uint32_t last_attempt_ms = 0U;
    for (;;)
    {
        const uint32_t now_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U);
        hand_tcp_poll((unsigned long)now_ms);
        if ((xEventGroupGetBits(network_events) & NETWORK_CONNECTED) == 0U)
        {
            if ((uint32_t)(now_ms - last_attempt_ms) >= delay_ms)
            {
                const esp_err_t status = esp_wifi_connect();
                if ((status != ESP_OK) && (status != ESP_ERR_WIFI_CONN))
                {
                    (void)xEventGroupClearBits(network_events, NETWORK_CONNECTED);
                }
                last_attempt_ms = now_ms;
                delay_ms = delay_ms >= 15000U ? 30000U : delay_ms * 2U;
                delay_ms += esp_random() % 251U;
            }
        }
        else
        {
            delay_ms = 1000U;
        }
        vTaskDelay(pdMS_TO_TICKS(10U) > 0U ? pdMS_TO_TICKS(10U) : 1U);
    }
}

bool hand_network_start(void)
{
    if (!APP_WIFI_ENABLED || (APP_WIFI_SSID[0] == '\0') || (APP_WIFI_PASSWORD[0] == '\0'))
    {
        return true;
    }
    if (attempted)
    {
        return started;
    }
    attempted = true;
    if ((strlen(APP_WIFI_SSID) > 32U) || (strlen(APP_WIFI_PASSWORD) < 8U) ||
        (strlen(APP_WIFI_PASSWORD) > 63U))
    {
        return false;
    }
    hand_tcp_init();
    network_events = xEventGroupCreateStatic(&network_events_storage);
    if (network_events == NULL)
    {
        return false;
    }
    if ((nvs_flash_init() != ESP_OK) || (esp_netif_init() != ESP_OK))
    {
        return false;
    }
    const esp_err_t event_status = esp_event_loop_create_default();
    if ((event_status != ESP_OK) && (event_status != ESP_ERR_INVALID_STATE))
    {
        return false;
    }
    if (esp_netif_create_default_wifi_sta() == NULL)
    {
        return false;
    }
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&init) != ESP_OK)
    {
        return false;
    }
    if ((esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, hand_network_event, NULL) != ESP_OK) ||
        (esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, hand_network_event, NULL) != ESP_OK))
    {
        return false;
    }
    wifi_config_t config = {0};
    memcpy(config.sta.ssid, APP_WIFI_SSID, strlen(APP_WIFI_SSID));
    memcpy(config.sta.password, APP_WIFI_PASSWORD, strlen(APP_WIFI_PASSWORD));
    config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    if ((esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) ||
        (esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK) ||
        (esp_wifi_set_config(WIFI_IF_STA, &config) != ESP_OK) || (esp_wifi_start() != ESP_OK))
    {
        return false;
    }
    started = xTaskCreateStatic(hand_network_reconnect, "hand_network", sizeof(reconnect_stack), NULL,
        1U, reconnect_stack, &reconnect_task_storage) != NULL;
    return started;
}
