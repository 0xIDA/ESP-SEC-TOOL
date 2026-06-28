#include "attack_common.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "lwip/err.h"
#include "lwip/sys.h"
#include "esp_netif.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "WIFI_AP";
static esp_netif_t *s_ap_netif = NULL;

// Minimal captive-portal DNS: answer all A queries with 192.168.4.1
static void dns_server_task(void *pvParameters)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "DNS socket failed: %s", strerror(errno));
        vTaskDelete(NULL);
        return;
    }

    struct sockaddr_in bind_addr = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        ESP_LOGE(TAG, "DNS bind failed");
        close(sock);
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "Captive portal DNS running on 0.0.0.0:53");

    uint8_t rx_buf[512];
    uint8_t tx_buf[512];
    while (true) {
        struct sockaddr_in src;
        socklen_t src_len = sizeof(src);
        int rx_len = recvfrom(sock, rx_buf, sizeof(rx_buf), 0,
                              (struct sockaddr *)&src, &src_len);
        if (rx_len < 17) continue;  // too small for a DNS query

        // Build DNS response: copy query, add A answer pointing to 192.168.4.1
        memcpy(tx_buf, rx_buf, rx_len);

        // Set QR=1, opcode=0, RA=1 in flags
        tx_buf[2] |= 0x80;  // response
        tx_buf[3] |= 0x80;  // RA

        // Answer count = 1
        tx_buf[7] = 1;

        // Append answer: pointer to question name (0xC00C), type A, class IN,
        // TTL 300, rdlength 4, data 192.168.4.1
        int off = rx_len;
        tx_buf[off++] = 0xC0; tx_buf[off++] = 0x0C;  // name pointer
        tx_buf[off++] = 0x00; tx_buf[off++] = 0x01;  // type A
        tx_buf[off++] = 0x00; tx_buf[off++] = 0x01;  // class IN
        tx_buf[off++] = 0x00; tx_buf[off++] = 0x00; tx_buf[off++] = 0x01; tx_buf[off++] = 0x2C;  // TTL 300
        tx_buf[off++] = 0x00; tx_buf[off++] = 0x04;  // rdlength
        tx_buf[off++] = 192; tx_buf[off++] = 168; tx_buf[off++] = 4; tx_buf[off++] = 1;

        sendto(sock, tx_buf, off, 0, (struct sockaddr *)&src, src_len);
    }
}

esp_err_t wifi_ap_init(void)
{
    // Initialize esp_netif (creates the TCP/IP thread)
    ESP_ERROR_CHECK(esp_netif_init());

    // Create AP netif
    s_ap_netif = esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    wifi_config_t ap_config = {
        .ap = {
            .ssid = AP_SSID_DEFAULT,
            .ssid_len = strlen(AP_SSID_DEFAULT),
            .channel = AP_CHANNEL_DEFAULT,
            .password = AP_PASS_DEFAULT,
            .max_connection = AP_MAX_CONN,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .beacon_interval = 100,
        },
    };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "WiFi AP started: SSID=%s, channel=%d", AP_SSID_DEFAULT, AP_CHANNEL_DEFAULT);

    // Wait for LWIP TCP/IP thread to be ready before starting DNS server
    vTaskDelay(pdMS_TO_TICKS(1000));

    // Start captive portal DNS
    xTaskCreate(dns_server_task, "dns_server", 4096, NULL, 5, NULL);

    return ESP_OK;
}
