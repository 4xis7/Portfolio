#include "main.h"

static const char *TAG = "APP_SWITCH";

#define BUTTON_PIN            BUTTON_GPIO
#define DEBOUNCE_DELAY_MS     50

static int buttonState = 1;
static int lastButtonState = 1;
static uint32_t lastDebounceTime = 0;

void switch_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BUTTON_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE
    };
    gpio_config(&io_conf);
}

static void button_monitor_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Button Task running on Core = %d", xPortGetCoreID());

    int init_read = gpio_get_level(BUTTON_PIN);
    buttonState = init_read;
    lastButtonState = init_read;

    for (;;)
    {
        int reading = gpio_get_level(BUTTON_PIN);

        if (reading != lastButtonState)
        {
            lastDebounceTime = (uint32_t)(esp_timer_get_time() / 1000);
        }

        if (((uint32_t)(esp_timer_get_time() / 1000) - lastDebounceTime) > DEBOUNCE_DELAY_MS)
        {
            if (reading != buttonState)
            {
                buttonState = reading;

                if (buttonState == 0) 
                {
                    ESP_LOGW(TAG, "--- BUTTON PRESSED: ENTER CONFIG MODE ---");
                    
                    nvs_handle_t main_nvs;
                    if (nvs_open(NVS_NAMESPACE_MAIN, NVS_READWRITE, &main_nvs) == ESP_OK) {
                        nvs_set_u8(main_nvs, KEY_FORCE_AP, 1); 
                        nvs_commit(main_nvs);
                        nvs_close(main_nvs);
                        
                        ESP_LOGW(TAG, "Restarting ESP32 to boot into Access Point...");
                        vTaskDelay(pdMS_TO_TICKS(500)); 
                        esp_restart(); 
                    } else {
                        ESP_LOGE(TAG, "Failed to open NVS for setting force_ap!");
                    }
                }
            }
        }

        lastButtonState = reading;
        vTaskDelay(pdMS_TO_TICKS(30));
    }
}

void start_switch_monitor_task(void)
{
    xTaskCreate(button_monitor_task, "button_monitor_task", 3072, NULL, 5, NULL);
}