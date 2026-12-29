#pragma once

#include "esp_http_server.h"

// HTTP (porta 80): /ca.crt. HTTPS (porta 443): /. Devolve o servidor HTTPS.
httpd_handle_t web_server_start(void);
