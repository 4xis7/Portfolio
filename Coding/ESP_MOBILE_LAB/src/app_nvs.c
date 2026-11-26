#include "main.h"

static const char *TAG = "APP_NVS";

void nvs_config_set_defaults(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(app_config_t));
    cfg->version      = CFG_VERSION;
    cfg->use_ethernet = true;
    strlcpy(cfg->wifi_ssid, "", sizeof(cfg->wifi_ssid));  
    strlcpy(cfg->wifi_pass, "", sizeof(cfg->wifi_pass));
    strlcpy(cfg->broker,   "", sizeof(cfg->broker));   
    cfg->port = 1883;
    strlcpy(cfg->username, "", sizeof(cfg->username));
    strlcpy(cfg->password, "", sizeof(cfg->password));
    strlcpy(cfg->client_id, "esp32_train",            sizeof(cfg->client_id));
    strlcpy(cfg->topic_out, "esp32_train/rs232/data", sizeof(cfg->topic_out));
    cfg->use_static_ip = false;
}

esp_err_t nvs_config_load(app_config_t *cfg)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "No saved config yet (%s) - using defaults", esp_err_to_name(err));
        nvs_config_set_defaults(cfg);
        return err;
    }

    size_t required_size = sizeof(app_config_t);
    app_config_t tmp = {0};
    err = nvs_get_blob(handle, NVS_KEY_BLOB, &tmp, &required_size);
    nvs_close(handle);

    if (err != ESP_OK || required_size != sizeof(app_config_t) || tmp.version != CFG_VERSION) {
        ESP_LOGW(TAG, "Stored config missing/invalid (%s) - using defaults", esp_err_to_name(err));
        nvs_config_set_defaults(cfg);
        return ESP_FAIL;
    }

    memcpy(cfg, &tmp, sizeof(app_config_t));
    ESP_LOGI(TAG, "Config loaded from NVS (broker=%s port=%u ethernet=%d)",
             cfg->broker, cfg->port, cfg->use_ethernet);
    return ESP_OK;
}

esp_err_t nvs_config_save(const app_config_t *cfg)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open (RW) failed: %s", esp_err_to_name(err));
        return err;
    }

    err = nvs_set_blob(handle, NVS_KEY_BLOB, cfg, sizeof(app_config_t));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Config saved to NVS");
    } else {
        ESP_LOGE(TAG, "Failed to save config: %s", esp_err_to_name(err));
    }
    return err;
}