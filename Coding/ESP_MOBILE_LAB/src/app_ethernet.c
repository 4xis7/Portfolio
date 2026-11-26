#include "main.h"

static const char *TAG = "APP_ETH";

#define ETH_SPI_HOST            SPI2_HOST
#define ETH_SPI_SCLK_PIN        GPIO_NUM_18
#define ETH_SPI_MISO_PIN        GPIO_NUM_19
#define ETH_SPI_MOSI_PIN        GPIO_NUM_23
#define ETH_SPI_CS_PIN          GPIO_NUM_5
#define ETH_INT_PIN             GPIO_NUM_4
#define ETH_SPI_CLOCK_MHZ       20
#define ETH_INIT_MAX_RETRY      5
#define ETH_INIT_RETRY_DELAY_MS 3000

static void eth_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    uint8_t mac_addr[6] = {0};
    esp_eth_handle_t eth_handle = *(esp_eth_handle_t *)event_data;

    switch (event_id) {
        case ETHERNET_EVENT_CONNECTED:
            esp_eth_ioctl(eth_handle, ETH_CMD_G_MAC_ADDR, mac_addr);
            ESP_LOGI(TAG, "Ethernet Link Connected! MAC: %02x:%02x:%02x:%02x:%02x:%02x",
                     mac_addr[0], mac_addr[1], mac_addr[2], mac_addr[3], mac_addr[4], mac_addr[5]);
            break;
        case ETHERNET_EVENT_DISCONNECTED:
            ESP_LOGW(TAG, "Ethernet Link Disconnected");
            s_net_got_ip = false;
            break;
        case ETHERNET_EVENT_START:
            ESP_LOGI(TAG, "Ethernet Interface Started");
            break;
        case ETHERNET_EVENT_STOP:
            ESP_LOGI(TAG, "Ethernet Interface Stopped");
            break;
        default:
            break;
    }
}

static esp_err_t eth_init_once(void)
{
    esp_err_t ret;

    spi_bus_config_t buscfg = {
        .miso_io_num = ETH_SPI_MISO_PIN, .mosi_io_num = ETH_SPI_MOSI_PIN,
        .sclk_io_num = ETH_SPI_SCLK_PIN, .quadwp_io_num = -1, .quadhd_io_num = -1,
    };
    ret = spi_bus_initialize(ETH_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) return ret;

    esp_netif_config_t netif_cfg = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *eth_netif = esp_netif_new(&netif_cfg);
    if (eth_netif == NULL) return ESP_FAIL;

    spi_device_interface_config_t spi_devcfg = {
        .mode = 0, .clock_speed_hz = ETH_SPI_CLOCK_MHZ * 1000 * 1000,
        .queue_size = 20, .spics_io_num = ETH_SPI_CS_PIN,
    };

    eth_w5500_config_t w5500_config = ETH_W5500_DEFAULT_CONFIG(ETH_SPI_HOST, &spi_devcfg);
    w5500_config.int_gpio_num = ETH_INT_PIN;

    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.phy_addr = 1; phy_config.reset_gpio_num = -1;

    esp_eth_mac_t *mac = esp_eth_mac_new_w5500(&w5500_config, &mac_config);
    esp_eth_phy_t *phy = esp_eth_phy_new_w5500(&phy_config);
    if (mac == NULL || phy == NULL) return ESP_FAIL;

    esp_eth_config_t eth_config = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t eth_handle = NULL;
    ret = esp_eth_driver_install(&eth_config, &eth_handle);
    if (ret != ESP_OK) return ret;

    uint8_t mac_addr[6] = {0x02, 0x00, 0x00, 0x01, 0x02, 0x03};
    esp_eth_ioctl(eth_handle, ETH_CMD_S_MAC_ADDR, mac_addr);
    esp_netif_attach(eth_netif, esp_eth_new_netif_glue(eth_handle));

    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, &eth_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, (esp_event_handler_t)&ip_event_handler, NULL));

    ret = esp_eth_start(eth_handle);
    if (ret != ESP_OK) return ret;

    if (g_cfg.use_static_ip && strlen(g_cfg.static_ip) > 0) {
        esp_netif_dhcpc_stop(eth_netif);
        
        esp_netif_ip_info_t ip_info = {0};
        ip4_addr_t tmp;
        ip4addr_aton(g_cfg.static_ip, &tmp); ip_info.ip.addr = tmp.addr;
        ip4addr_aton(g_cfg.gateway, &tmp);   ip_info.gw.addr = tmp.addr;
        ip4addr_aton(g_cfg.netmask, &tmp);   ip_info.netmask.addr = tmp.addr;
        
        esp_netif_set_ip_info(eth_netif, &ip_info);
        ESP_LOGI(TAG, "Configuring Static IP mode: %s", g_cfg.static_ip);
    } else {
        ESP_LOGI(TAG, "Configuring DHCP Client mode");
    }

    return ESP_OK;
}

void eth_init_with_retry(void)
{
    for (int attempt = 1; attempt <= ETH_INIT_MAX_RETRY; attempt++) {
        if (eth_init_once() == ESP_OK) return;
        vTaskDelay(pdMS_TO_TICKS(ETH_INIT_RETRY_DELAY_MS));
    }
    ESP_LOGE(TAG, "Ethernet failed completely -> Hardware resetting...");
    esp_restart();
}