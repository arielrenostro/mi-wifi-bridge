#include "esp_err.h"
#include "nvs_flash.h"

#include "web_server.h"
#include "wifi_ap.h"
#include "ws_bridge.h"

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    wifi_ap_start();
    ws_bridge_start(web_server_start());
}
