/*
 * SPDX-FileCopyrightText: 2021-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The coprocessor's application.
 *
 * There is almost nothing here on purpose: the esp-hosted component's
 * coprocessor side brings itself up (the transport, the RPC layer, the Wi-Fi
 * feature), and the application only has to give it the two things the
 * framework cannot do for itself - a place to keep its state (NVS) and an
 * event loop for the features to post to.
 */

#include "esp_log.h"
#include "esp_event.h"
#include "nvs_flash.h"

#include "esp_check.h"

static const char *TAG = "network_adapter";

void app_main(void)
{
    ESP_LOGI(TAG, "ESP-Hosted coprocessor starting...");

    /* Initialize NVS */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* create default event loop */
    ESP_ERROR_CHECK(esp_event_loop_create_default());
}
