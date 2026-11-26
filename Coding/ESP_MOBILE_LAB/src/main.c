#include "main.h"

static const char *TAG = "APP_MAIN";

/* ============================ Global Variables ============================ */
app_config_t g_cfg; 

esp_mqtt_client_handle_t s_mqtt_client = NULL;
volatile bool s_mqtt_connected = false; 
volatile bool s_net_got_ip     = false; 
static char *s_cert_pem = NULL;
static char  s_mqtt_uri[160];

/* -------------------------------------------------------------------------
 * ฟังก์ชันสร้าง X.509 PEM Certificate จากสายอักขระ Base64
 * ---------------------------------------------------------------------- */
static char *build_pem_from_base64(const char *b64)
{
    size_t len = strlen(b64);
    if (len == 0) return NULL;
    size_t lines   = (len + 63) / 64;
    size_t out_len = strlen("-----BEGIN CERTIFICATE-----\n") + len + lines + strlen("-----END CERTIFICATE-----\n") + 8;
    char *out = malloc(out_len);
    if (!out) return NULL;

    size_t pos = 0;
    pos += snprintf(out + pos, out_len - pos, "-----BEGIN CERTIFICATE-----\n");
    for (size_t i = 0; i < len; i += 64) {
        size_t chunk = (len - i) < 64 ? (len - i) : 64;
        memcpy(out + pos, b64 + i, chunk);
        pos += chunk;
        out[pos++] = '\n';
    }
    pos += snprintf(out + pos, out_len - pos, "-----END CERTIFICATE-----\n");
    out[pos] = '\0';
    return out;
}

/* -------------------------------------------------------------------------
 * MQTT Event Handler & Start Function
 * ---------------------------------------------------------------------- */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                                int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;
    switch (event->event_id) {
        case MQTT_EVENT_CONNECTED:
            ESP_LOGI(TAG, "MQTT Connected successfully");
            s_mqtt_connected = true;
            esp_mqtt_client_publish(s_mqtt_client, "esp32_train/status", "online", 0, 1, 1);
            break;
        case MQTT_EVENT_DISCONNECTED:
            ESP_LOGW(TAG, "MQTT Disconnected");
            s_mqtt_connected = false;
            break;
        case MQTT_EVENT_PUBLISHED:
            ESP_LOGI(TAG, "MQTT ACK received. msg_id=%d", event->msg_id);
            break;
        case MQTT_EVENT_ERROR:
            ESP_LOGE(TAG, "MQTT Error (type=%d)", event->error_handle->error_type);
            break;
        default:
            break;
    }
}

void mqtt_start(const app_config_t *cfg)
{
    bool use_tls = strlen(cfg->cert_base64) > 0;
    snprintf(s_mqtt_uri, sizeof(s_mqtt_uri), "%s://%s:%u", use_tls ? "mqtts" : "mqtt", cfg->broker, cfg->port);

    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = s_mqtt_uri,
        .credentials.username = strlen(cfg->username) ? cfg->username : NULL,
        .credentials.authentication.password = strlen(cfg->password) ? cfg->password : NULL,
        .credentials.client_id = strlen(cfg->client_id) ? cfg->client_id : NULL,
    };

    if (use_tls) {
        if (s_cert_pem) free(s_cert_pem);
        s_cert_pem = build_pem_from_base64(cfg->cert_base64);
        if (s_cert_pem) mqtt_cfg.broker.verification.certificate = s_cert_pem;
    }

    ESP_LOGI(TAG, "Connecting to MQTT via: %s", s_mqtt_uri);
    s_mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(s_mqtt_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(s_mqtt_client);
}

// Event handler ส่วนกลางสำหรับรับ IP (สำหรับทั้ง Wi-Fi และ Ethernet)
void ip_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    ESP_LOGI(TAG, "Network IP Assigned: " IPSTR, IP2STR(&event->ip_info.ip));
    s_net_got_ip = true;

    if (s_mqtt_client == NULL) {
        mqtt_start(&g_cfg);
    }
}

/* -------------------------------------------------------------------------
 * ฟังก์ชันเริ่มการทำงานของเน็ตเวิร์กโหมดปกติ (เลือกระหว่าง Ethernet หรือ Wi-Fi)
 * ---------------------------------------------------------------------- */
void start_normal_network(void) 
{
    if (g_cfg.use_ethernet) {
        ESP_LOGI(TAG, "Starting Normal Mode via Ethernet...");
        eth_init_with_retry();
    } 
    else {
        start_normal_wifi();
    }
}

/* =========================================================================
 * Application Entry Point (app_main)
 * ========================================================================= */
void app_main(void)
{
    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "ISR service failed");
    }

    // 1. Initialize NVS Flash
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_err);

    // 2. โหลด Config หลักจาก NVS
    nvs_config_load(&g_cfg);

    // 3. เริ่มต้น GPIO ของสวิตช์
    switch_init();

    // 4. เริ่มต้นระบบ LwIP core netif และ Event loop
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    // 5. โหลดไดรเวอร์ Wi-Fi เพื่อเตรียมพร้อม
    wifi_init_config_t wifi_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wifi_cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    // 6. ตรวจสอบเงื่อนไขการตัดเข้าโหมดตั้งค่า (Access Point)
    nvs_handle_t main_nvs;
    uint8_t force_ap = 0;
    
    if (nvs_open(NVS_NAMESPACE_MAIN, NVS_READWRITE, &main_nvs) == ESP_OK) {
        nvs_get_u8(main_nvs, KEY_FORCE_AP, &force_ap);
        nvs_close(main_nvs); 
    }

    vTaskDelay(pdMS_TO_TICKS(50)); // ดีเลย์เพื่อเสถียรภาพสวิตช์

    bool has_config = (strlen(g_cfg.broker) > 0);

    // เช็กเงื่อนไขการเข้าโหมด AP
    if (gpio_get_level(BUTTON_GPIO) == 0 || force_ap == 1 || !has_config) {
        ESP_LOGW(TAG, "Entering Configuration Mode (Access Point)...");
        
        if (nvs_open(NVS_NAMESPACE_MAIN, NVS_READWRITE, &main_nvs) == ESP_OK) {
            nvs_set_u8(main_nvs, KEY_FORCE_AP, 0);
            nvs_commit(main_nvs);
            nvs_close(main_nvs); 
        }

        start_access_point();
    } 
    else {
        ESP_LOGI(TAG, "Valid configuration found. Booting into Normal Mode...");
        start_normal_network();
    }

    // 7. สตาร์ทตัวรับข้อมูลพอร์ตซีเรียล RS232 (UART2)
    rs232_init();
    start_rs232_tasks();
    
    // 8. สตาร์ท Task ตรวจสอบปุ่มกดสวิตช์
    start_switch_monitor_task();
}