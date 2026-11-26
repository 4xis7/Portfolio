#include "main.h"

static const char *TAG = "APP_WIFI";

static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "Wi-Fi disconnected, trying to reconnect...");
        s_net_got_ip = false;
        esp_wifi_connect();
    }
}

void start_access_point(void)
{
    ESP_LOGI(TAG, "Starting Access Point Mode...");
    
    esp_netif_t *ap_netif = esp_netif_create_default_wifi_ap();
    assert(ap_netif);

    wifi_config_t ap_config = {
        .ap = {
            .ssid = "ESP32_CONFIG_WIFI",
            .ssid_len = strlen("ESP32_CONFIG_WIFI"),
            .password = "12345678", 
            .max_connection = 4,
            .authmode = WIFI_AUTH_WPA2_PSK
        },
    };
    
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    // เรียกเปิดใช้งาน HTTP Server จากหน้า web_config.c
    ESP_ERROR_CHECK(web_server_init_all()); 
}

void start_normal_wifi(void)
{
    ESP_LOGI(TAG, "Starting Normal Mode via Wi-Fi Station...");
    
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();
    assert(sta_netif);

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, (esp_event_handler_t)&ip_event_handler, NULL));

    wifi_config_t sta_config = {0};
    strlcpy((char*)sta_config.sta.ssid, g_cfg.wifi_ssid, sizeof(sta_config.sta.ssid));
    strlcpy((char*)sta_config.sta.password, g_cfg.wifi_pass, sizeof(sta_config.sta.password));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_connect();
}