#include "main.h"

static const char *TAG = "APP_WEBSERVER";

static const char *guess_content_type(const char *path)
{
    if (strstr(path, ".html")) return "text/html";
    if (strstr(path, ".css"))  return "text/css";
    if (strstr(path, ".js"))   return "application/javascript";
    if (strstr(path, ".json")) return "application/json";
    if (strstr(path, ".ico"))  return "image/x-icon";
    return "text/plain";
}

static esp_err_t static_file_handler(httpd_req_t *req)
{
    char filepath[600];
    if (strcmp(req->uri, "/") == 0) {
        snprintf(filepath, sizeof(filepath), "%s/index.html", SPIFFS_BASE_PATH);
    } else {
        snprintf(filepath, sizeof(filepath), "%s%s", SPIFFS_BASE_PATH, req->uri);
    }

    FILE *f = fopen(filepath, "r");
    if (!f) {
        httpd_resp_send_404(req);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, guess_content_type(filepath));
    char chunk[512];
    size_t read_bytes;
    while ((read_bytes = fread(chunk, 1, sizeof(chunk), f)) > 0) {
        if (httpd_resp_send_chunk(req, chunk, read_bytes) != ESP_OK) {
            fclose(f);
            httpd_resp_send_chunk(req, NULL, 0);
            return ESP_FAIL;
        }
    }
    fclose(f);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

static esp_err_t api_config_get_handler(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "use_ethernet", g_cfg.use_ethernet);
    cJSON_AddStringToObject(root, "wifi_ssid", g_cfg.wifi_ssid);
    cJSON_AddStringToObject(root, "wifi_pass", g_cfg.wifi_pass);
    cJSON_AddStringToObject(root, "broker", g_cfg.broker);
    cJSON_AddNumberToObject(root, "port", g_cfg.port);
    cJSON_AddStringToObject(root, "username", g_cfg.username);
    cJSON_AddStringToObject(root, "cert_base64", g_cfg.cert_base64);
    cJSON_AddStringToObject(root, "client_id", g_cfg.client_id);
    cJSON_AddStringToObject(root, "topic_out", g_cfg.topic_out);
    cJSON_AddBoolToObject(root, "use_static_ip", g_cfg.use_static_ip);
    cJSON_AddStringToObject(root, "static_ip", g_cfg.static_ip);
    cJSON_AddStringToObject(root, "gateway", g_cfg.gateway);
    cJSON_AddStringToObject(root, "netmask", g_cfg.netmask);

    const char *json_str = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json_str);

    free((void *)json_str);
    cJSON_Delete(root);
    return ESP_OK;
}

static char *read_request_body(httpd_req_t *req)
{
    if (req->content_len <= 0 || req->content_len > POST_BODY_MAX_LEN) {
        ESP_LOGE(TAG, "POST body length invalid/too big: %d", req->content_len);
        return NULL;
    }

    char *buf = malloc(req->content_len + 1);
    if (!buf) return NULL;

    int total_read = 0;
    while (total_read < req->content_len) {
        int r = httpd_req_recv(req, buf + total_read, req->content_len - total_read);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
            free(buf);
            return NULL;
        }
        total_read += r;
    }
    buf[total_read] = '\0';
    return buf;
}

static void json_get_string(cJSON *root, const char *key, char *out, size_t out_len)
{
    cJSON *item = cJSON_GetObjectItem(root, key);
    if (item && cJSON_IsString(item) && item->valuestring) {
        strlcpy(out, item->valuestring, out_len);
    }
}

static void restart_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

static esp_err_t api_config_post_handler(httpd_req_t *req)
{
    char *body = read_request_body(req);
    if (!body) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Body too large or unreadable");
        return ESP_FAIL;
    }

    cJSON *root = cJSON_Parse(body);
    free(body);
    if (!root) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    // รับค่าโหมดเครือข่ายหลัก
    cJSON *eth_item = cJSON_GetObjectItem(root, "use_ethernet");
    if (eth_item) {
        g_cfg.use_ethernet = cJSON_IsTrue(eth_item);
    } else {
        g_cfg.use_ethernet = true; // Default fallback
    }

    json_get_string(root, "wifi_ssid", g_cfg.wifi_ssid, sizeof(g_cfg.wifi_ssid));
    json_get_string(root, "wifi_pass", g_cfg.wifi_pass, sizeof(g_cfg.wifi_pass));
    json_get_string(root, "broker",   g_cfg.broker,   sizeof(g_cfg.broker));
    json_get_string(root, "username", g_cfg.username, sizeof(g_cfg.username));

    cJSON *item = cJSON_GetObjectItem(root, "password");
    if (item && cJSON_IsString(item) && strlen(item->valuestring) > 0) {
        strlcpy(g_cfg.password, item->valuestring, sizeof(g_cfg.password));
    }

    json_get_string(root, "cert_base64", g_cfg.cert_base64, sizeof(g_cfg.cert_base64));
    json_get_string(root, "client_id",   g_cfg.client_id,   sizeof(g_cfg.client_id));
    json_get_string(root, "topic_out",   g_cfg.topic_out,   sizeof(g_cfg.topic_out));

    item = cJSON_GetObjectItem(root, "port");
    if (item && cJSON_IsNumber(item)) g_cfg.port = (uint16_t)item->valueint;

    item = cJSON_GetObjectItem(root, "use_static_ip");
    if (item) g_cfg.use_static_ip = cJSON_IsTrue(item);

    json_get_string(root, "static_ip", g_cfg.static_ip, sizeof(g_cfg.static_ip));
    json_get_string(root, "gateway",   g_cfg.gateway,   sizeof(g_cfg.gateway));
    json_get_string(root, "netmask",   g_cfg.netmask,   sizeof(g_cfg.netmask));

    cJSON_Delete(root);

    // สั่งบันทึกข้อมูลลง NVS (เรียกฟังก์ชันข้ามไฟล์ไปที่ app_nvs.c)
    esp_err_t err = nvs_config_save(&g_cfg);
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to save config");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\",\"message\":\"Saved. Rebooting...\"}");

    ESP_LOGI(TAG, "New config saved via web form, rebooting in 1.5s");
    xTaskCreate(restart_task, "restart_task", 2048, NULL, 5, NULL);

    return ESP_OK;
}

esp_err_t web_server_init_all(void)
{
    // เรียกเมาท์ระบบไฟล์ข้ามไฟล์ไปยัง app_spiffs.c
    esp_err_t ret = spiffs_mount();
    if (ret != ESP_OK) {
        return ret;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.stack_size   = 8192;
    config.max_uri_handlers = 8;

    httpd_handle_t server = NULL;
    ret = httpd_start(&server, &config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(ret));
        return ret;
    }

    static const httpd_uri_t uri_api_get = {
        .uri = "/api/config", .method = HTTP_GET, .handler = api_config_get_handler,
    };
    static const httpd_uri_t uri_api_post = {
        .uri = "/api/config", .method = HTTP_POST, .handler = api_config_post_handler,
    };
    static const httpd_uri_t uri_static = {
        .uri = "/*", .method = HTTP_GET, .handler = static_file_handler,
    };

    httpd_register_uri_handler(server, &uri_api_get);
    httpd_register_uri_handler(server, &uri_api_post);
    httpd_register_uri_handler(server, &uri_static);

    ESP_LOGI(TAG, "Web server started completely.");
    return ESP_OK;
}