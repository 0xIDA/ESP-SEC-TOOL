#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

// AP configuration
#define AP_SSID_DEFAULT     "ESP-SEC-TOOL"
#define AP_PASS_DEFAULT     "12345678"
#define AP_CHANNEL_DEFAULT  1
#define AP_MAX_CONN         4

// WebSocket/HTTP
#define WS_PATH             "/ws"
#define HTTP_PORT           80

// Scan limits
#define MAX_AP_LIST         32
#define MAX_BLE_DEVICES     32
#define MAX_BEACON_SSIDS    16
#define MAX_SSID_LEN        32

// Attack types
typedef enum {
    ATTACK_NONE = 0,
    ATTACK_WIFI_DEAUTH,
    ATTACK_WIFI_BEACON_SPAM,
    ATTACK_BLE_ADV_SPAM,
    ATTACK_BLE_SPOOF,
    ATTACK_BLE_JAM,
} attack_type_t;

// Attack state
typedef struct {
    attack_type_t type;
    bool running;
    char target_bssid[18];      // "AA:BB:CC:DD:EE:FF"
    uint8_t target_channel;
    char beacon_ssids[MAX_BEACON_SSIDS][MAX_SSID_LEN];
    uint8_t beacon_ssid_count;
    uint32_t packets_sent;
} attack_state_t;

extern attack_state_t g_attack;

// WiFi AP
esp_err_t wifi_ap_init(void);

// Web server + WebSocket
esp_err_t web_server_init(void);
void ws_send_text(const char *data, size_t len);

// Command handler
void cmd_handler_process(const char *json_str, size_t len);

// WiFi scanner
esp_err_t wifi_scanner_start(void);
esp_err_t wifi_scanner_stop(void);

// WiFi attacks
esp_err_t wifi_attacks_deauth_start(const char *bssid, uint8_t channel);
esp_err_t wifi_attacks_deauth_stop(void);
esp_err_t wifi_attacks_beacon_start(const char ssids[][MAX_SSID_LEN], uint8_t count);
esp_err_t wifi_attacks_beacon_stop(void);
void wifi_attacks_task(void *pvParameters);

// BLE scanner
esp_err_t ble_scanner_init(void);
esp_err_t ble_scanner_start(uint32_t duration);
esp_err_t ble_scanner_stop(void);

// BLE attacks
esp_err_t ble_attacks_init(void);
esp_err_t ble_attacks_adv_spam_start(uint32_t count);
esp_err_t ble_attacks_adv_spam_stop(void);
esp_err_t ble_attacks_spoof_start(const char *addr);
esp_err_t ble_attacks_spoof_stop(void);
esp_err_t ble_attacks_jam_start(const char *addr);
esp_err_t ble_attacks_jam_stop(void);

// Utility: send JSON event to all WS clients
void send_event(const char *event_type, const char *payload);
