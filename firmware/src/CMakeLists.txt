idf_component_register(
    SRCS "main.c" "wifi_ap.c" "web_server.c" "bt_bridge.c" "ws_bridge.c" "proto_json.c"
    INCLUDE_DIRS "."
    # Precisa casar com board_build.embed_txtfiles no platformio.ini
    EMBED_TXTFILES "../certs/ca.crt" "../certs/server.crt" "../certs/server.key"
    REQUIRES esp_wifi esp_netif esp_event nvs_flash esp_http_server esp_https_server bt esp_timer
)
