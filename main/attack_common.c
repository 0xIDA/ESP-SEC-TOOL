#include "attack_common.h"
#include <string.h>

// Defined in web_server.c
extern void cache_event(const char *json);

attack_state_t g_attack = {
    .type = ATTACK_NONE,
    .running = false,
    .target_bssid = "",
    .target_channel = 0,
    .beacon_ssids = {{0}},
    .beacon_ssid_count = 0,
    .packets_sent = 0,
};

void send_event(const char *event_type, const char *payload)
{
    if (!event_type || !payload) return;
    size_t total = strlen(event_type) + strlen(payload) + 20;
    char *buf = malloc(total);
    if (!buf) return;
    snprintf(buf, total, "{\"event\":\"%s\",%s}", event_type, payload);
    size_t len = strlen(buf);
    // Send via WebSocket
    ws_send_text(buf, len);
    // Also cache for HTTP polling fallback
    cache_event(buf);
    free(buf);
}
