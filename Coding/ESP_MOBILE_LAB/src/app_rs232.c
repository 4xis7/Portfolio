#include "main.h"
#include <string.h>

static const char *TAG = "APP_RS232";

#define RS232_UART_PORT       UART_NUM_2
#define RS232_TX_PIN          GPIO_NUM_26
#define RS232_RX_PIN          GPIO_NUM_25
#define RS232_BAUD_RATE       9600
#define RS232_BUF_SIZE        1024
#define RS232_TASK_STACK      8192
// ปรับเพิ่ม Timeout เป็น 300ms เพื่อให้แน่ใจว่าเครื่องวัดส่งข้อความยาว ๆ จบครบถ้วนในก้อนเดียว
#define RS232_READ_TIMEOUT_MS 300

/**
 * @brief ฟังก์ชันสำหรับจัดการพวกเครื่องหมาย " หรือ \ ในข้อมูล RS232 เพื่อป้องกันไม่ให้ JSON พัง
 */
static void escape_json_string(const char *src, char *dest, size_t dest_max_len)
{
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j < (dest_max_len - 2); i++) {
        // หากเจอเครื่องหมาย " หรือ \ หรืออักขระควบคุม ให้ใส่ \ นำหน้า (Escape)
        if (src[i] == '"' || src[i] == '\\') {
            if (j < dest_max_len - 3) {
                dest[j++] = '\\';
                dest[j++] = src[i];
            }
        } else if (src[i] == '\r' || src[i] == '\n') {
            // แปลงขึ้นบรรทัดใหม่ให้กลายเป็นตัวอักษร \n ใน JSON payload
            if (j < dest_max_len - 3) {
                dest[j++] = '\\';
                dest[j++] = (src[i] == '\r') ? 'r' : 'n';
            }
        } else if (src[i] < 32) {
            // ละทิ้งอักขระควบคุมอื่น ๆ ที่แสดงผลไม่ได้
        } else {
            dest[j++] = src[i];
        }
    }
    dest[j] = '\0';
}

/**
 * @brief ฟังก์ชันแพ็ค JSON และส่งออกทาง MQTT
 */
static void rs232_publish_json(const char *payload)
{
    if (s_net_got_ip && s_mqtt_connected && s_mqtt_client != NULL) {
        // ขยายขนาดบัฟเฟอร์เพื่อความปลอดภัยในการจัดการข้อมูลยาว ๆ
        static char escaped_payload[1536];
        static char json_data[2048]; 
        
        // แปลงข้อความดิบให้ปลอดภัยสำหรับ JSON ก่อน
        escape_json_string(payload, escaped_payload, sizeof(escaped_payload));
        
        int json_len = snprintf(json_data, sizeof(json_data), 
                                "{\"device\":\"dc329829-0333-4699-a6f6-a6834fd3c23a\","
                                "\"template\":\"FO\","
                                "\"payload\":\"%s\"}", 
                                escaped_payload);

        esp_mqtt_client_publish(s_mqtt_client, g_cfg.topic_out, json_data, json_len, 1, 0);
        ESP_LOGI(TAG, "MQTT Published: %s", json_data);
    } else {
        ESP_LOGW(TAG, "Network not ready -> dropping buffer: %s", payload);
    }
}

void rs232_init(void)
{
    uart_config_t uart_config = {
        .baud_rate = RS232_BAUD_RATE, .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(RS232_UART_PORT, RS232_BUF_SIZE * 2, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(RS232_UART_PORT, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(RS232_UART_PORT, RS232_TX_PIN, RS232_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

static void rs232_read_task(void *arg)
{
    esp_task_wdt_add(NULL);
    
    uint8_t *rx_buf = (uint8_t *) malloc(RS232_BUF_SIZE);
    if (rx_buf == NULL) esp_restart();

    static char line_buf[RS232_BUF_SIZE];
    static int line_idx = 0;

    while (1) {
        int len = uart_read_bytes(RS232_UART_PORT, rx_buf, RS232_BUF_SIZE - 1, pdMS_TO_TICKS(RS232_READ_TIMEOUT_MS));
        esp_task_wdt_reset();

        if (len > 0) {
            for (int i = 0; i < len; i++) {
                char c = rx_buf[i];

                if (c == '\n') {
                    line_buf[line_idx] = '\0';

                    if (line_idx > 0 && line_buf[line_idx - 1] == '\r') {
                        line_buf[line_idx - 1] = '\0';
                        line_idx--; 
                    }

                    if (line_idx > 0) {
                        ESP_LOGI(TAG, "RS232 Read Line (NL): %s", line_buf);
                        rs232_publish_json(line_buf);
                    }
                    line_idx = 0;
                } 
                else {
                    if (line_idx < (RS232_BUF_SIZE - 1)) {
                        line_buf[line_idx++] = c;
                    } else {
                        ESP_LOGW(TAG, "Line buffer overflow, resetting...");
                        line_idx = 0;
                    }
                }
            }
        } 
        else {
            // กรณีเกิด Timeout (ไม่มีข้อมูลใหม่ส่งเข้ามาเพิ่มในช่วงเวลาที่กำหนด)
            if (line_idx > 0) {
                line_buf[line_idx] = '\0';

                if (line_buf[line_idx - 1] == '\r') {
                    line_buf[line_idx - 1] = '\0';
                    line_idx--;
                }

                if (line_idx > 0) {
                    ESP_LOGI(TAG, "RS232 Read Line (Timeout): %s", line_buf);
                    rs232_publish_json(line_buf);
                }
                line_idx = 0;
            }
        }
    }
    
    free(rx_buf);
    vTaskDelete(NULL);
}

void start_rs232_tasks(void)
{
    xTaskCreate(rs232_read_task, "rs232_read_task", RS232_TASK_STACK, NULL, 10, NULL);
}