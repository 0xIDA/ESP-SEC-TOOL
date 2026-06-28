#include "attack_common.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "MAIN";

void app_main(void)
{
    ESP_LOGI(TAG, "=== ESP32 Security Testing Toolkit ===");
    ESP_LOGI(TAG, "For authorized security testing only.");

    // NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    ESP_ERROR_CHECK(esp_event_loop_create_default());

    // WiFi AP + STA
    ESP_ERROR_CHECK(wifi_ap_init());

    // Give LWIP time to fully initialize
    vTaskDelay(pdMS_TO_TICKS(500));

    // HTTP server + WebSocket
    ESP_ERROR_CHECK(web_server_init());

    // BLE scanner + attacks
    ESP_ERROR_CHECK(ble_scanner_init());
    ESP_ERROR_CHECK(ble_attacks_init());

    ESP_LOGI(TAG, "All systems ready.");
    ESP_LOGI(TAG, "Connect to WiFi AP: %s (pass: %s)", AP_SSID_DEFAULT, AP_PASS_DEFAULT);
    ESP_LOGI(TAG, "Open http://192.168.4.1 in your browser");
}
