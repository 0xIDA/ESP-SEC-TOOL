#include "attack_common.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "BLE_SCAN";

// Stored BLE device list
typedef struct {
    esp_bd_addr_t bdaddr;
    char          name[32];
    int8_t        rssi;
    bool          valid;
} ble_device_t;

static ble_device_t s_ble_devices[MAX_BLE_DEVICES];
static bool s_ble_scanning = false;
static bool s_ble_inited = false;
static TaskHandle_t s_ble_result_task = NULL;

static ble_device_t *find_or_add_device(const esp_bd_addr_t addr)
{
    for (int i = 0; i < MAX_BLE_DEVICES; i++) {
        if (s_ble_devices[i].valid &&
            memcmp(s_ble_devices[i].bdaddr, addr, 6) == 0)
            return &s_ble_devices[i];
    }
    for (int i = 0; i < MAX_BLE_DEVICES; i++) {
        if (!s_ble_devices[i].valid) {
            memset(&s_ble_devices[i], 0, sizeof(ble_device_t));
            memcpy(s_ble_devices[i].bdaddr, addr, 6);
            s_ble_devices[i].valid = true;
            return &s_ble_devices[i];
        }
    }
    return NULL;
}

static void send_ble_scan_results(void)
{
    char buf[2048];
    int off = 0;
    off += snprintf(buf + off, sizeof(buf) - off, "\"devices\":[");

    bool first = true;
    for (int i = 0; i < MAX_BLE_DEVICES; i++) {
        if (!s_ble_devices[i].valid) continue;
        if (!first) off += snprintf(buf + off, sizeof(buf) - off, ",");
        first = false;

        const uint8_t *a = s_ble_devices[i].bdaddr;
        off += snprintf(buf + off, sizeof(buf) - off,
            "{\"addr\":\"%02X:%02X:%02X:%02X:%02X:%02X\",\"name\":\"%s\",\"rssi\":%d}",
            a[0], a[1], a[2], a[3], a[4], a[5],
            s_ble_devices[i].name,
            s_ble_devices[i].rssi);
    }
    off += snprintf(buf + off, sizeof(buf) - off, "]");
    send_event("ble_scan_result", buf);
}

// Parse advertising data for device name (local name)
// Uses the ESP-IDF built-in resolver which handles both adv data and scan response
static void parse_adv_name(const uint8_t *adv_data, uint8_t adv_data_len,
                            uint8_t scan_rsp_len, char *name, int name_len)
{
    name[0] = '\0';

    // Total length = advertising data + scan response data
    // The ble_adv buffer contains both concatenated
    int total_len = adv_data_len + scan_rsp_len;

    // Try Complete Local Name first (type 0x09)
    uint8_t name_len_out = 0;
    uint8_t *name_data = esp_ble_resolve_adv_data_by_type(
        (uint8_t *)adv_data, total_len,
        ESP_BLE_AD_TYPE_NAME_CMPL, &name_len_out);

    if (name_data && name_len_out > 0 && name_len_out < name_len) {
        memcpy(name, name_data, name_len_out);
        name[name_len_out] = '\0';
        return;
    }

    // Try Shortened Local Name (type 0x08)
    name_data = esp_ble_resolve_adv_data_by_type(
        (uint8_t *)adv_data, total_len,
        ESP_BLE_AD_TYPE_NAME_SHORT, &name_len_out);

    if (name_data && name_len_out > 0 && name_len_out < name_len) {
        memcpy(name, name_data, name_len_out);
        name[name_len_out] = '\0';
        return;
    }

    // No name found, leave as empty string
}

// Separate task to send periodic BLE scan results (doesn't block the WS handler)
static void ble_result_task(void *pvParameters)
{
    ESP_LOGI(TAG, "BLE result task started");
    while (s_ble_scanning) {
        vTaskDelay(pdMS_TO_TICKS(2000));
        if (s_ble_scanning) {
            send_ble_scan_results();
        }
    }
    // Final results
    send_ble_scan_results();
    send_event("scan_done", "\"type\":\"ble\"");
    s_ble_result_task = NULL;
    ESP_LOGI(TAG, "BLE result task ended");
    vTaskDelete(NULL);
}

static void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT:
        ESP_LOGI(TAG, "Scan params set, status=%d", param->scan_param_cmpl.status);
        break;

    case ESP_GAP_BLE_SCAN_START_COMPLETE_EVT:
        if (param->scan_start_cmpl.status != ESP_BT_STATUS_SUCCESS) {
            ESP_LOGE(TAG, "Scan start failed: %d", param->scan_start_cmpl.status);
            s_ble_scanning = false;
        } else {
            ESP_LOGI(TAG, "BLE scan started");
        }
        break;

    case ESP_GAP_BLE_SCAN_RESULT_EVT:
        if (!s_ble_scanning) break;
        if (param->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT) {
            ble_device_t *dev = find_or_add_device(param->scan_rst.bda);
            if (!dev) break;
            dev->rssi = param->scan_rst.rssi;
            parse_adv_name(param->scan_rst.ble_adv, param->scan_rst.adv_data_len,
                           param->scan_rst.scan_rsp_len,
                           dev->name, sizeof(dev->name));
        } else if (param->scan_rst.search_evt == ESP_GAP_SEARCH_INQ_CMPL_EVT) {
            ESP_LOGI(TAG, "BLE scan complete (duration ended)");
            // Don't set s_ble_scanning=false here - let the result task handle it
            // The result task will send final results and scan_done event
        }
        break;

    case ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT:
        ESP_LOGI(TAG, "BLE scan stopped");
        // s_ble_scanning is set to false by ble_scanner_stop()
        // The result task will send final results
        break;

    default:
        break;
    }
}

esp_err_t ble_scanner_init(void)
{
    if (s_ble_inited) return ESP_OK;

    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT));

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt_cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BLE));
    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    ESP_ERROR_CHECK(esp_ble_gap_register_callback(gap_event_handler));

    // Set scan parameters
    esp_ble_scan_params_t scan_params = {
        .scan_type = BLE_SCAN_TYPE_ACTIVE,
        .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
        .scan_filter_policy = BLE_SCAN_FILTER_ALLOW_ALL,
        .scan_interval = 0x50,
        .scan_window = 0x30,
    };
    ESP_ERROR_CHECK(esp_ble_gap_set_scan_params(&scan_params));

    memset(s_ble_devices, 0, sizeof(s_ble_devices));
    s_ble_inited = true;
    ESP_LOGI(TAG, "BLE scanner initialized");
    return ESP_OK;
}

esp_err_t ble_scanner_start(uint32_t duration)
{
    if (!s_ble_inited) return ESP_ERR_INVALID_STATE;
    if (s_ble_scanning) return ESP_ERR_INVALID_STATE;

    memset(s_ble_devices, 0, sizeof(s_ble_devices));
    s_ble_scanning = true;

    // duration 0 = continuous (scan for 30s, we keep the result task running)
    uint32_t scan_dur = duration ? duration : 30;
    esp_err_t ret = esp_ble_gap_start_scanning(scan_dur);
    if (ret != ESP_OK) {
        s_ble_scanning = false;
        ESP_LOGE(TAG, "Failed to start scan: %s", esp_err_to_name(ret));
        return ret;
    }

    // Start result task in background (non-blocking)
    xTaskCreate(ble_result_task, "ble_result", 4096, NULL, 5, &s_ble_result_task);

    return ESP_OK;
}

esp_err_t ble_scanner_stop(void)
{
    if (!s_ble_scanning) return ESP_OK;
    s_ble_scanning = false;
    esp_ble_gap_stop_scanning();
    // The result task will send final results and scan_done event
    return ESP_OK;
}
