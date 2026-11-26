#ifndef MAIN_H
#define MAIN_H

/* =========================================================================
 * [ส่วนที่ 1] รวบรวมไลบรารีมาตรฐานและไลบรารีของ ESP-IDF
 * ========================================================================= */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_eth.h"
#include "esp_eth_mac_w5500.h"
#include "esp_eth_phy_w5500.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "mqtt_client.h"
#include "esp_task_wdt.h"
#include "lwip/ip4_addr.h"
#include "esp_wifi.h" 
#include "esp_timer.h" 
#include "esp_http_server.h"
#include "esp_spiffs.h"
#include "esp_vfs.h"
#include "cJSON.h"

/* =========================================================================
 * [ส่วนที่ 2] โครงสร้างข้อมูลคอนฟิกูเรชัน และค่ามาโครต่างๆ
 * ========================================================================= */
#define TEMPLATE             "RS232_JSON_FORMAT"
#define UUID                 "ESP32_TRAIN_001"
#define BUTTON_GPIO          GPIO_NUM_14
#define NVS_NAMESPACE_MAIN   "system_state"
#define KEY_FORCE_AP         "force_ap"

#define CFG_STR_LEN          128
#define CFG_IP_LEN           16
#define CFG_CERT_LEN         4096
#define CFG_VERSION          1

typedef struct {
    uint32_t version;
    bool     use_ethernet;
    char     wifi_ssid[32];      
    char     wifi_pass[64];      
    char     broker[CFG_STR_LEN];
    uint16_t port;
    char     username[CFG_STR_LEN];
    char     password[CFG_STR_LEN];
    char     cert_base64[CFG_CERT_LEN];
    char     client_id[CFG_STR_LEN];
    char     topic_out[CFG_STR_LEN];
    bool     use_static_ip;
    char     static_ip[CFG_IP_LEN];
    char     gateway[CFG_IP_LEN];
    char     netmask[CFG_IP_LEN];
} app_config_t;

// ประกาศเพื่อให้ไฟล์อื่นๆ สามารถเรียกใช้ตัวแปรโครงสร้างนี้ได้
extern app_config_t g_cfg;

#define NVS_NAMESPACE       "app_cfg"
#define NVS_KEY_BLOB        "cfg_blob"
#define SPIFFS_BASE_PATH    "/spiffs"
#define POST_BODY_MAX_LEN   (CFG_CERT_LEN + 2048)

/* =========================================================================
 * [ส่วนที่ 3] ฟังก์ชันต้นแบบ (Forward Declarations) ของโมดูลย่อย
 * ========================================================================= */

// Main & Network Common (จาก main.c)
void start_normal_network(void);
void ip_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data);
void mqtt_start(const app_config_t *cfg);
extern esp_mqtt_client_handle_t s_mqtt_client;
extern volatile bool s_mqtt_connected;
extern volatile bool s_net_got_ip;

// Wi-Fi (จาก app_wifi.c)
void start_access_point(void);
void start_normal_wifi(void);

// Ethernet (จาก app_ethernet.c)
void eth_init_with_retry(void);

// RS232 (จาก app_rs232.c)
void rs232_init(void);
void start_rs232_tasks(void);

// Switch & NVS Force AP (จาก app_switch.c)
void switch_init(void);
void start_switch_monitor_task(void);

// NVS Storage Manager (จาก app_nvs.c)
void nvs_config_set_defaults(app_config_t *cfg);
esp_err_t nvs_config_load(app_config_t *cfg);
esp_err_t nvs_config_save(const app_config_t *cfg);

// SPIFFS File System (จาก app_spiffs.c)
esp_err_t spiffs_mount(void);

// Web Server Configuration (จาก app_webserver.c)
esp_err_t web_server_init_all(void);

#endif /* MAIN_H */