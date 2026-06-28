#include "attack_common.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdlib.h>

static const char *TAG = "CMD";

// Minimal JSON string value extractor.
// Finds "key":"value" and copies value (without quotes) into out.
// Returns length of value, or -1 if not found.
static int json_get_string(const char *json, const char *key, char *out, int out_len)
{
    // Search for "key"
    char search[64];
    snprintf(search, sizeof(search), "\"%s\"", key);
    const char *p = strstr(json, search);
    if (!p) return -1;
    p += strlen(search);
    // Skip : and whitespace and opening quote
    while (*p && (*p == ':' || *p == ' ' || *p == '\t')) p++;
    if (*p != '"') return -1;
    p++;
    int i = 0;
    while (*p && *p != '"' && i < out_len - 1) {
        if (*p == '\\' && *(p + 1)) {
            p++;
        }
        out[i++] = *p++;
    }
    out[i] = '\0';
    return i;
}

// Extract a numeric value for "key":number
static bool json_get_int(const char *json, const char *key, int *out)
{
    char search[64];
    snprintf(search, sizeof(search), "\"%s\"", key);
    const char *p = strstr(json, search);
    if (!p) return false;
    p += strlen(search);
    while (*p && (*p == ':' || *p == ' ' || *p == '\t')) p++;
    if (*p < '0' || *p > '9') return false;
    *out = atoi(p);
    return true;
}

// Extract "action":"start" or "stop"
static bool json_is_action(const char *json, const char *action)
{
    char buf[16];
    if (json_get_string(json, "action", buf, sizeof(buf)) < 0) return false;
    return strcmp(buf, action) == 0;
}

// Extract SSID array from "ssids":["a","b","c"]
static int json_get_ssids(const char *json, char ssids[][MAX_SSID_LEN], int max)
{
    const char *p = strstr(json, "\"ssids\"");
    if (!p) return 0;
    p = strstr(p, "[");
    if (!p) return 0;
    p++;
    int count = 0;
    while (*p && count < max) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (*p != '"') break;
        p++;
        int i = 0;
        while (*p && *p != '"' && i < MAX_SSID_LEN - 1) {
            if (*p == '\\' && *(p + 1)) p++;
            ssids[count][i++] = *p++;
        }
        ssids[count][i] = '\0';
        count++;
        if (*p == '"') p++;
    }
    return count;
}

void cmd_handler_process(const char *json_str, size_t len)
{
    ESP_LOGI(TAG, "CMD: %.*s", (int)len, json_str);

    char cmd[32];
    if (json_get_string(json_str, "cmd", cmd, sizeof(cmd)) < 0) {
        ESP_LOGW(TAG, "No 'cmd' field in message");
        return;
    }

    bool start = json_is_action(json_str, "start");
    bool stop  = json_is_action(json_str, "stop");

    if (strcmp(cmd, "wifi_scan") == 0) {
        if (start) {
            wifi_scanner_start();
        } else if (stop) {
            wifi_scanner_stop();
        }
    }
    else if (strcmp(cmd, "wifi_deauth") == 0) {
        if (start) {
            char bssid[18] = {0};
            int channel = 1;
            json_get_string(json_str, "bssid", bssid, sizeof(bssid));
            json_get_int(json_str, "channel", &channel);
            wifi_attacks_deauth_start(bssid, (uint8_t)channel);
        } else if (stop) {
            wifi_attacks_deauth_stop();
        }
    }
    else if (strcmp(cmd, "wifi_beacon_spam") == 0) {
        if (start) {
            char ssids[MAX_BEACON_SSIDS][MAX_SSID_LEN] = {{0}};
            int count = json_get_ssids(json_str, ssids, MAX_BEACON_SSIDS);
            if (count > 0) {
                wifi_attacks_beacon_start(ssids, (uint8_t)count);
            }
        } else if (stop) {
            wifi_attacks_beacon_stop();
        }
    }
    else if (strcmp(cmd, "ble_scan") == 0) {
        int duration = 0;
        json_get_int(json_str, "duration", &duration);
        if (start) {
            ble_scanner_start((uint32_t)duration);
        } else if (stop) {
            ble_scanner_stop();
        }
    }
    else if (strcmp(cmd, "ble_adv_spam") == 0) {
        int count = 50;
        json_get_int(json_str, "count", &count);
        if (start) {
            ble_attacks_adv_spam_start((uint32_t)count);
        } else if (stop) {
            ble_attacks_adv_spam_stop();
        }
    }
    else if (strcmp(cmd, "ble_spoof") == 0) {
        if (start) {
            char addr[18] = {0};
            json_get_string(json_str, "addr", addr, sizeof(addr));
            ble_attacks_spoof_start(addr);
        } else if (stop) {
            ble_attacks_spoof_stop();
        }
    }
    else if (strcmp(cmd, "ble_jam") == 0) {
        if (start) {
            char addr[18] = {0};
            json_get_string(json_str, "addr", addr, sizeof(addr));
            ble_attacks_jam_start(addr);
        } else if (stop) {
            ble_attacks_jam_stop();
        }
    }
    else {
        ESP_LOGW(TAG, "Unknown cmd: %s", cmd);
    }

    // Restart command
    if (strcmp(cmd, "restart") == 0) {
        ESP_LOGI(TAG, "Restarting ESP32...");
        send_event("restart", "\"msg\":\"Rebooting...\"");
        vTaskDelay(pdMS_TO_TICKS(500));
        esp_restart();
    }
}
