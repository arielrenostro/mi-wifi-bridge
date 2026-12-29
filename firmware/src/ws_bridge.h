#pragma once

#include "esp_http_server.h"

// Registra o WebSocket /ws (protocolo do ADR 0001) e inicia o Bluetooth.
void ws_bridge_start(httpd_handle_t server);
