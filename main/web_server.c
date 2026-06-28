#include "attack_common.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <string.h>

static const char *TAG = "WEB";

// Embedded web assets (from EMBED_FILES in CMakeLists)
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");
extern const uint8_t style_css_start[]  asm("_binary_style_css_start");
extern const uint8_t style_css_end[]    asm("_binary_style_css_end");
extern const uint8_t app_js_start[]     asm("_binary_app_js_start");
extern const uint8_t app_js_end[]       asm("_binary_app_js_end");

// WebSocket client tracking
#define MAX_WS_CLIENTS 4
static httpd_handle_t s_server = NULL;
static int s_ws_fds[MAX_WS_CLIENTS];
static SemaphoreHandle_t s_ws_mutex = NULL;

static void ws_init_clients(void)
{
    for (int i = 0; i < MAX_WS_CLIENTS; i++)
        s_ws_fds[i] = -1;
}

static int ws_add_client(int fd)
{
    xSemaphoreTake(s_ws_mutex, portMAX_DELAY);
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        if (s_ws_fds[i] == -1) {
            s_ws_fds[i] = fd;
            xSemaphoreGive(s_ws_mutex);
            return 0;
        }
    }
    xSemaphoreGive(s_ws_mutex);
    return -1;
}

static void ws_remove_client(int fd)
{
    xSemaphoreTake(s_ws_mutex, portMAX_DELAY);
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        if (s_ws_fds[i] == fd) {
            s_ws_fds[i] = -1;
            break;
        }
    }
    xSemaphoreGive(s_ws_mutex);
}

void ws_send_text(const char *data, size_t len)
{
    if (!s_server || !data || len == 0) return;
    httpd_ws_frame_t ws_pkt;
    memset(&ws_pkt, 0, sizeof(ws_pkt));
    ws_pkt.type = HTTPD_WS_TYPE_TEXT;
    ws_pkt.payload = (uint8_t *)data;
    ws_pkt.len = len;
    ws_pkt.final = true;

    xSemaphoreTake(s_ws_mutex, portMAX_DELAY);
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        if (s_ws_fds[i] != -1) {
            esp_err_t ret = httpd_ws_send_frame_async(s_server, s_ws_fds[i], &ws_pkt);
            if (ret != ESP_OK) {
                ESP_LOGW(TAG, "ws send to fd=%d failed: %s", s_ws_fds[i], esp_err_to_name(ret));
                s_ws_fds[i] = -1;  // remove dead client
            }
        }
    }
    xSemaphoreGive(s_ws_mutex);
}

// --- HTTP Handlers ---

static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    const size_t len = index_html_end - index_html_start;
    httpd_resp_send(req, (const char *)index_html_start, len);
    return ESP_OK;
}

static esp_err_t css_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/css");
    const size_t len = style_css_end - style_css_start;
    httpd_resp_send(req, (const char *)style_css_start, len);
    return ESP_OK;
}

static esp_err_t js_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/javascript");
    const size_t len = app_js_end - app_js_start;
    httpd_resp_send(req, (const char *)app_js_start, len);
    return ESP_OK;
}

// Post-handshake callback: track client after WS upgrade completes
static esp_err_t ws_post_handshake_cb(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    ws_add_client(fd);
    ESP_LOGI(TAG, "WS client handshake done: fd=%d", fd);
    return ESP_OK;
}

// WebSocket handler - called for each data frame (NOT for handshake)
static esp_err_t ws_handler(httpd_req_t *req)
{
    // First get the frame length
    httpd_ws_frame_t ws_pkt;
    memset(&ws_pkt, 0, sizeof(ws_pkt));
    ws_pkt.type = HTTPD_WS_TYPE_TEXT;

    esp_err_t ret = httpd_ws_recv_frame(req, &ws_pkt, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "WS recv frame len failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "WS frame: type=%d, len=%d", ws_pkt.type, ws_pkt.len);

    // Handle close frame
    if (ws_pkt.type == HTTPD_WS_TYPE_CLOSE) {
        int fd = httpd_req_to_sockfd(req);
        ws_remove_client(fd);
        ESP_LOGI(TAG, "WS close from fd=%d", fd);
        return ESP_OK;
    }

    // Only handle text frames
    if (ws_pkt.type != HTTPD_WS_TYPE_TEXT || ws_pkt.len == 0) {
        return ESP_OK;
    }

    // Allocate buffer for payload
    uint8_t *buf = malloc(ws_pkt.len + 1);
    if (!buf) {
        ESP_LOGE(TAG, "WS malloc failed for %d bytes", ws_pkt.len + 1);
        return ESP_ERR_NO_MEM;
    }

    ws_pkt.payload = buf;
    ret = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "WS recv payload failed: %s", esp_err_to_name(ret));
        free(buf);
        return ret;
    }

    // Null-terminate and process command
    buf[ws_pkt.len] = '\0';
    ESP_LOGI(TAG, "WS received: %s", (char *)buf);
    cmd_handler_process((char *)buf, ws_pkt.len);

    free(buf);
    return ESP_OK;
}

// Handle socket close
static void ws_close_handler(httpd_handle_t hd, int sockfd)
{
    ws_remove_client(sockfd);
    ESP_LOGI(TAG, "WS fd=%d closed", sockfd);
}

// HTTP POST /api/cmd - fallback for when WebSocket doesn't work
// Body is the JSON command string
static esp_err_t api_cmd_handler(httpd_req_t *req)
{
    char buf[1024];
    int len = req->content_len;
    if (len <= 0 || len >= (int)sizeof(buf)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad request");
        return ESP_OK;
    }

    int ret = httpd_req_recv(req, buf, len);
    if (ret <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Failed to recv body");
        return ESP_OK;
    }
    buf[ret] = '\0';

    ESP_LOGI(TAG, "HTTP POST /api/cmd: %s", buf);
    cmd_handler_process(buf, ret);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"ok\":true}", 11);
    return ESP_OK;
}

// HTTP GET /api/events - returns the latest cached events as JSON array
// This is a polling fallback for when WebSocket doesn't work
#define MAX_EVENT_CACHE 8
#define MAX_EVENT_LEN 512
static char s_event_cache[MAX_EVENT_CACHE][MAX_EVENT_LEN];
static int s_event_count = 0;
static SemaphoreHandle_t s_event_mutex = NULL;

void cache_event(const char *json)
{
    if (!s_event_mutex) return;
    xSemaphoreTake(s_event_mutex, portMAX_DELAY);
    if (s_event_count < MAX_EVENT_CACHE) {
        strncpy(s_event_cache[s_event_count], json, MAX_EVENT_LEN - 1);
        s_event_cache[s_event_count][MAX_EVENT_LEN - 1] = '\0';
        s_event_count++;
    }
    xSemaphoreGive(s_event_mutex);
}

static esp_err_t api_events_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    char buf[4096];
    int off = 0;
    off += snprintf(buf + off, sizeof(buf) - off, "[");

    xSemaphoreTake(s_event_mutex, portMAX_DELAY);
    for (int i = 0; i < s_event_count; i++) {
        if (i > 0) off += snprintf(buf + off, sizeof(buf) - off, ",");
        off += snprintf(buf + off, sizeof(buf) - off, "%s", s_event_cache[i]);
    }
    s_event_count = 0;  // Clear after read
    xSemaphoreGive(s_event_mutex);

    off += snprintf(buf + off, sizeof(buf) - off, "]");
    httpd_resp_send(req, buf, off);
    return ESP_OK;
}

esp_err_t web_server_init(void)
{
    ws_init_clients();
    s_ws_mutex = xSemaphoreCreateMutex();
    s_event_mutex = xSemaphoreCreateMutex();

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = HTTP_PORT;
    config.max_uri_handlers = 8;
    config.lru_purge_enable = true;
    config.max_open_sockets = MAX_WS_CLIENTS + 2;
    config.close_fn = ws_close_handler;

    esp_err_t ret = httpd_start(&s_server, &config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "HTTP server start failed: %s", esp_err_to_name(ret));
        return ret;
    }

    // Register URI handlers
    static const httpd_uri_t index_uri = {
        .uri = "/", .method = HTTP_GET, .handler = index_handler
    };
    static const httpd_uri_t css_uri = {
        .uri = "/style.css", .method = HTTP_GET, .handler = css_handler
    };
    static const httpd_uri_t js_uri = {
        .uri = "/app.js", .method = HTTP_GET, .handler = js_handler
    };
    static const httpd_uri_t cmd_uri = {
        .uri = "/api/cmd", .method = HTTP_POST, .handler = api_cmd_handler
    };
    static const httpd_uri_t events_uri = {
        .uri = "/api/events", .method = HTTP_GET, .handler = api_events_handler
    };
    static const httpd_uri_t ws_uri = {
        .uri = WS_PATH,
        .method = HTTP_GET,
        .handler = ws_handler,
        .is_websocket = true,
        .handle_ws_control_frames = true,
        .ws_post_handshake_cb = ws_post_handshake_cb,
    };

    httpd_register_uri_handler(s_server, &index_uri);
    httpd_register_uri_handler(s_server, &css_uri);
    httpd_register_uri_handler(s_server, &js_uri);
    httpd_register_uri_handler(s_server, &cmd_uri);
    httpd_register_uri_handler(s_server, &events_uri);
    httpd_register_uri_handler(s_server, &ws_uri);

    ESP_LOGI(TAG, "HTTP server + WebSocket on port %d", HTTP_PORT);
    return ESP_OK;
}
