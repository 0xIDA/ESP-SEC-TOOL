#include "attack_common.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "WIFI_SCAN";

// Stored AP list
typedef struct {
    uint8_t bssid[6];
    char    ssid[MAX_SSID_LEN];
    int8_t  rssi;
    uint8_t channel;
    uint8_t authmode;
    bool    valid;
} ap_info_t;

static ap_info_t s_ap_list[MAX_AP_LIST];
static bool s_scanning = false;

static const char *auth_to_str(uint8_t auth)
{
    switch (auth) {
        case WIFI_AUTH_OPEN:          return "OPEN";
        case WIFI_AUTH_WEP:           return "WEP";
        case WIFI_AUTH_WPA_PSK:       return "WPA";
        case WIFI_AUTH_WPA2_PSK:      return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK:  return "WPA/WPA2";
        case WIFI_AUTH_WPA3_PSK:      return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
        default:                      return "WPA2";
    }
}

static void send_scan_results(void)
{
    char buf[2048];
    int off = 0;
    off += snprintf(buf + off, sizeof(buf) - off, "\"aps\":[");

    bool first = true;
    for (int i = 0; i < MAX_AP_LIST; i++) {
        if (!s_ap_list[i].valid) continue;
        if (!first) off += snprintf(buf + off, sizeof(buf) - off, ",");
        first = false;

        const uint8_t *b = s_ap_list[i].bssid;
        off += snprintf(buf + off, sizeof(buf) - off,
            "{\"ssid\":\"%s\",\"bssid\":\"%02X:%02X:%02X:%02X:%02X:%02X\","
            "\"rssi\":%d,\"ch\":%d,\"auth\":\"%s\"}",
            s_ap_list[i].ssid,
            b[0], b[1], b[2], b[3], b[4], b[5],
            s_ap_list[i].rssi,
            s_ap_list[i].channel,
            auth_to_str(s_ap_list[i].authmode));
    }
    off += snprintf(buf + off, sizeof(buf) - off, "]");
    send_event("wifi_scan_result", buf);
}

// Scan task: runs blocking scan, then sends results after radio returns to AP channel
static void scan_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Scan task started");

    // Blocking scan - this will disconnect clients briefly while scanning other channels
    wifi_scan_config_t scan_config = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = true,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        .scan_time = {
            .active = { .min = 120, .max = 200 },
            .passive = 360,
        },
        .home_chan_dwell_time = 30,
        .channel_bitmap = {
            .ghz_2_channels = 0x7FFE,  // all 2.4GHz channels 1-14
            .ghz_5_channels = 0,
        },
        .coex_background_scan = false,
    };

    // Blocking scan = true: waits for scan to complete before returning
    esp_err_t ret = esp_wifi_scan_start(&scan_config, true);
    ESP_LOGI(TAG, "Blocking scan returned: %s", esp_err_to_name(ret));

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Scan failed: %s", esp_err_to_name(ret));
        s_scanning = false;
        send_event("scan_done", "\"type\":\"wifi\",\"error\":true");
        vTaskDelete(NULL);
        return;
    }

    // Get scan results
    uint16_t ap_count = 0;
    esp_wifi_scan_get_ap_num(&ap_count);
    ESP_LOGI(TAG, "Found %d APs", ap_count);

    memset(s_ap_list, 0, sizeof(s_ap_list));

    if (ap_count > 0) {
        wifi_ap_record_t *aps = malloc(sizeof(wifi_ap_record_t) * ap_count);
        if (aps) {
            uint16_t count = ap_count;
            ret = esp_wifi_scan_get_ap_records(&count, aps);
            if (ret == ESP_OK) {
                for (int i = 0; i < count && i < MAX_AP_LIST; i++) {
                    memcpy(s_ap_list[i].bssid, aps[i].bssid, 6);
                    strncpy(s_ap_list[i].ssid, (char *)aps[i].ssid, MAX_SSID_LEN - 1);
                    s_ap_list[i].ssid[MAX_SSID_LEN - 1] = '\0';
                    s_ap_list[i].rssi = aps[i].rssi;
                    s_ap_list[i].channel = aps[i].primary;
                    s_ap_list[i].authmode = aps[i].authmode;
                    s_ap_list[i].valid = true;
                    ESP_LOGI(TAG, "  AP[%d]: %s ch=%d rssi=%d", i, s_ap_list[i].ssid, s_ap_list[i].channel, s_ap_list[i].rssi);
                }
            }
            free(aps);
        }
    }

    // IMPORTANT: Wait for radio to return to AP channel and phone to reconnect.
    // The scan hops across all 14 channels, disconnecting the phone.
    // After scan completes, radio returns to channel 1 but phone needs time
    // to reconnect and re-establish the WebSocket.
    // We wait 5 seconds, then send results. The HTTP polling fallback will
    // also pick up the cached events even if WS hasn't reconnected yet.
    ESP_LOGI(TAG, "Scan done, waiting 5s for clients to reconnect...");
    vTaskDelay(pdMS_TO_TICKS(5000));

    // Send results multiple times to ensure delivery after reconnect
    s_scanning = false;
    send_scan_results();
    send_event("scan_done", "\"type\":\"wifi\"");
    ESP_LOGI(TAG, "Scan results sent (attempt 1): %d APs", ap_count);

    // Send again after 2 more seconds in case WS was still reconnecting
    vTaskDelay(pdMS_TO_TICKS(2000));
    send_scan_results();
    send_event("scan_done", "\"type\":\"wifi\"");
    ESP_LOGI(TAG, "Scan results sent (attempt 2): %d APs", ap_count);

    vTaskDelete(NULL);
}

esp_err_t wifi_scanner_start(void)
{
    if (s_scanning) {
        ESP_LOGW(TAG, "Already scanning");
        return ESP_ERR_INVALID_STATE;
    }

    // Clear list
    memset(s_ap_list, 0, sizeof(s_ap_list));
    s_scanning = true;

    ESP_LOGI(TAG, "Starting WiFi scan task (blocking, all channels)");

    // Run scan in a separate task so it doesn't block the HTTP/WS handler
    xTaskCreate(scan_task, "wifi_scan", 6144, NULL, 5, NULL);

    return ESP_OK;
}

esp_err_t wifi_scanner_stop(void)
{
    ESP_LOGI(TAG, "Stopping WiFi scan");
    s_scanning = false;
    esp_wifi_scan_stop();
    return ESP_OK;
}
