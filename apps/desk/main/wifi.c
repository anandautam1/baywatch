/* Wi-Fi for the desk hub. Same approach as the camera (main/wifi.c): station
 * with credentials from sdkconfig.local, own access point as fallback, mDNS.
 * A copy rather than shared code, so the camera build stays byte-identical.
 * Difference: after the first join the desk keeps reconnecting forever. */
#include "wifi.h"

#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/timers.h"
#include "sdkconfig.h"
#if CONFIG_DESK_MDNS
#include "mdns.h"
#endif

static const char *TAG = "wifi";

#define GOT_IP_BIT BIT0
#define FAIL_BIT BIT1
#define STA_RETRIES 5
#define RECONNECT_MS 5000

static EventGroupHandle_t s_events;
static TimerHandle_t s_retry;
static int s_retries;
static bool s_joined;      /* joined once: from now on, retry forever */
static volatile bool s_up;
static bool s_ap;
static char s_ssid[33];
static char s_ip[16] = "0.0.0.0";

static void retry_cb(TimerHandle_t t)
{
    (void)t;
    esp_wifi_connect();
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_up = false;
        if (s_joined) {
            ESP_LOGW(TAG, "Wi-Fi lost; retrying every %d s", RECONNECT_MS / 1000);
            xTimerStart(s_retry, 0);
        } else if (s_retries++ < STA_RETRIES) {
            esp_wifi_connect();
        } else {
            xEventGroupSetBits(s_events, FAIL_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = (const ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
        s_retries = 0;
        s_joined = true;
        s_up = true;
        xEventGroupSetBits(s_events, GOT_IP_BIT);
    }
}

static bool try_sta(void)
{
    if (strlen(CONFIG_DESK_STA_SSID) == 0) {
        return false;
    }
    esp_netif_t *sta = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(sta, CONFIG_DESK_HOSTNAME);
    wifi_config_t wc = {0};
    strlcpy((char *)wc.sta.ssid, CONFIG_DESK_STA_SSID, sizeof(wc.sta.ssid));
    strlcpy((char *)wc.sta.password, CONFIG_DESK_STA_PASSWORD, sizeof(wc.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "joining \"%s\"...", CONFIG_DESK_STA_SSID);

    const EventBits_t bits = xEventGroupWaitBits(s_events, GOT_IP_BIT | FAIL_BIT, pdFALSE,
                                                 pdFALSE, pdMS_TO_TICKS(20000));
    if (bits & GOT_IP_BIT) {
        strlcpy(s_ssid, CONFIG_DESK_STA_SSID, sizeof(s_ssid));
        return true;
    }
    ESP_LOGW(TAG, "could not join \"%s\"; starting own access point", CONFIG_DESK_STA_SSID);
    s_retries = STA_RETRIES + 1;
    esp_wifi_stop();
    return false;
}

static void start_ap(void)
{
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_ssid, sizeof(s_ssid), "BAYWATCH-DESK-%02X%02X", mac[4], mac[5]);

    esp_netif_create_default_wifi_ap();
    wifi_config_t wc = {0};
    strlcpy((char *)wc.ap.ssid, s_ssid, sizeof(wc.ap.ssid));
    wc.ap.ssid_len = (uint8_t)strlen(s_ssid);
    wc.ap.channel = 6;
    wc.ap.max_connection = 4;
    const char *pw = CONFIG_DESK_AP_PASSWORD;
    if (strlen(pw) >= 8) {
        strlcpy((char *)wc.ap.password, pw, sizeof(wc.ap.password));
        wc.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        if (strlen(pw) > 0) {
            ESP_LOGW(TAG, "AP password shorter than 8 chars; access point is open");
        }
        wc.ap.authmode = WIFI_AUTH_OPEN;
    }
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    strlcpy(s_ip, "192.168.4.1", sizeof(s_ip));
    s_ap = true;
    s_up = true;
    ESP_LOGI(TAG, "access point \"%s\" up (%s)", s_ssid,
             wc.ap.authmode == WIFI_AUTH_OPEN ? "open" : "WPA2");
}

esp_err_t wifi_start(void)
{
    s_events = xEventGroupCreate();
    s_retry = xTimerCreate("wifi_retry", pdMS_TO_TICKS(RECONNECT_MS), pdFALSE, NULL, retry_cb);
    /* esp_netif_init and the default event loop may already exist (Matter
     * starts them); both calls are safe to repeat. */
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));

    if (!try_sta()) {
        start_ap();
    }

#if CONFIG_DESK_MDNS
    if (mdns_init() == ESP_OK) {
        mdns_hostname_set(CONFIG_DESK_HOSTNAME);
        mdns_instance_name_set("Baywatch Desk");
        mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
        ESP_LOGI(TAG, "open http://%s/ or http://%s.local/", s_ip, CONFIG_DESK_HOSTNAME);
    } else {
        ESP_LOGW(TAG, "mDNS failed to start; open http://%s/", s_ip);
    }
#else
    ESP_LOGI(TAG, "open http://%s/ (mDNS off)", s_ip);
#endif
    return ESP_OK;
}

#if CONFIG_DESK_MATTER
/* Matter mode: the Matter stack owns Wi-Fi (joins, reconnects, its own
 * mDNS for commissioning). We only watch it, so the page shows the address,
 * and add baywatch-desk.local as a delegated mDNS host next to Matter's
 * own MAC-based host name. */
static void on_matter_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_up = false;
        return;
    }
    if (base != IP_EVENT || id != IP_EVENT_STA_GOT_IP) {
        return;
    }
    const ip_event_got_ip_t *ev = (const ip_event_got_ip_t *)data;
    snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
    wifi_config_t wc;
    if (esp_wifi_get_config(WIFI_IF_STA, &wc) == ESP_OK) {
        strlcpy(s_ssid, (const char *)wc.sta.ssid, sizeof(s_ssid));
    }
    s_up = true;
#if CONFIG_DESK_MDNS
    mdns_ip_addr_t addr = {0};
    addr.addr.type = ESP_IPADDR_TYPE_V4;
    addr.addr.u_addr.ip4.addr = ev->ip_info.ip.addr;
    mdns_delegate_hostname_remove(CONFIG_DESK_HOSTNAME);
    if (mdns_delegate_hostname_add(CONFIG_DESK_HOSTNAME, &addr) == ESP_OK) {
        mdns_service_add_for_host(NULL, "_http", "_tcp", CONFIG_DESK_HOSTNAME, 80, NULL, 0);
        ESP_LOGI(TAG, "open http://%s/ or http://%s.local/", s_ip, CONFIG_DESK_HOSTNAME);
        return;
    }
#endif
    ESP_LOGI(TAG, "open http://%s/", s_ip);
}

void wifi_attach_matter(void)
{
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_matter_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_matter_event, NULL);
    /* Already joined before we registered (Matter connects at start)? */
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    if (sta && esp_netif_get_ip_info(sta, &ip) == ESP_OK && ip.ip.addr != 0) {
        ip_event_got_ip_t ev = {0};
        ev.ip_info = ip;
        on_matter_event(NULL, IP_EVENT, IP_EVENT_STA_GOT_IP, &ev);
    }
}
#endif

bool wifi_is_ap(void) { return s_ap; }
bool wifi_connected(void) { return s_up; }
const char *wifi_ssid(void) { return s_ssid; }
const char *wifi_ip(void) { return s_ip; }
