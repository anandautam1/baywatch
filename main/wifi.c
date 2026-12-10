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
#include "mdns.h"

static const char *TAG = "wifi";

#define GOT_IP_BIT BIT0
#define FAIL_BIT BIT1
#define STA_RETRIES 5

static EventGroupHandle_t s_events;
static int s_retries;
static bool s_ap;
static char s_ssid[33];
static char s_ip[16] = "0.0.0.0";

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_retries++ < STA_RETRIES) {
            esp_wifi_connect();
        } else {
            xEventGroupSetBits(s_events, FAIL_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = (const ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
        s_retries = 0;
        xEventGroupSetBits(s_events, GOT_IP_BIT);
    }
}

static bool try_sta(void)
{
    if (strlen(CONFIG_BAYWATCH_STA_SSID) == 0) {
        return false;
    }
    esp_netif_create_default_wifi_sta();
    wifi_config_t wc = {0};
    strlcpy((char *)wc.sta.ssid, CONFIG_BAYWATCH_STA_SSID, sizeof(wc.sta.ssid));
    strlcpy((char *)wc.sta.password, CONFIG_BAYWATCH_STA_PASSWORD, sizeof(wc.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "joining \"%s\"...", CONFIG_BAYWATCH_STA_SSID);

    const EventBits_t bits = xEventGroupWaitBits(s_events, GOT_IP_BIT | FAIL_BIT, pdFALSE,
                                                 pdFALSE, pdMS_TO_TICKS(20000));
    if (bits & GOT_IP_BIT) {
        strlcpy(s_ssid, CONFIG_BAYWATCH_STA_SSID, sizeof(s_ssid));
        return true;
    }
    ESP_LOGW(TAG, "could not join \"%s\"; starting own access point", CONFIG_BAYWATCH_STA_SSID);
    /* Stop reconnect attempts before switching to AP mode. */
    s_retries = STA_RETRIES + 1;
    esp_wifi_stop();
    return false;
}

static void start_ap(void)
{
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_ssid, sizeof(s_ssid), "BAYWATCH-%02X%02X", mac[4], mac[5]);

    esp_netif_create_default_wifi_ap();
    wifi_config_t wc = {0};
    strlcpy((char *)wc.ap.ssid, s_ssid, sizeof(wc.ap.ssid));
    wc.ap.ssid_len = (uint8_t)strlen(s_ssid);
    wc.ap.channel = 6;
    wc.ap.max_connection = 4;
    const char *pw = CONFIG_BAYWATCH_AP_PASSWORD;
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
    ESP_LOGI(TAG, "access point \"%s\" up (%s)", s_ssid,
             wc.ap.authmode == WIFI_AUTH_OPEN ? "open" : "WPA2");
}

esp_err_t wifi_start(void)
{
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));

    if (!try_sta()) {
        start_ap();
    }

    if (mdns_init() == ESP_OK) {
        mdns_hostname_set(CONFIG_BAYWATCH_HOSTNAME);
        mdns_instance_name_set("Baywatch camera");
        mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    } else {
        ESP_LOGW(TAG, "mDNS failed to start");
    }
    ESP_LOGI(TAG, "open http://%s/ or http://%s.local/", s_ip, CONFIG_BAYWATCH_HOSTNAME);
    return ESP_OK;
}

bool wifi_is_ap(void)
{
    return s_ap;
}

const char *wifi_ssid(void)
{
    return s_ssid;
}

const char *wifi_ip(void)
{
    return s_ip;
}
