#include "diag.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "diag_main";

void app_main(void)
{
    ESP_LOGI(TAG, "esp32s3-diag boot");

    esp_err_t r = nvs_flash_init();
    if (r == ESP_ERR_NVS_NO_FREE_PAGES || r == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    ring_log_init();
    ESP_LOGI(TAG, "ring_log ready");

    wifi_mgr_init();
    ESP_LOGI(TAG, "wifi_mgr ready");

    web_server_init();
    ESP_LOGI(TAG, "web_server ready");

    usb_explorer_init();
    ESP_LOGI(TAG, "usb_explorer ready");

    spectrometer_probe_init();
    ESP_LOGI(TAG, "spectrometer_probe ready");

    ESP_LOGI(TAG, "esp32s3-diag boot complete, entering idle loop");
    spectrometer_probe_start();
    ESP_LOGI(TAG, "spectrometer_probe autostart");
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}