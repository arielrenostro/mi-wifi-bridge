#include "web_server.h"

#include <stdint.h>

#include "esp_http_server.h"
#include "esp_https_server.h"
#include "esp_log.h"
#include "esp_system.h"
extern const uint8_t ca_crt_start[] asm("_binary_ca_crt_start");
extern const uint8_t ca_crt_end[] asm("_binary_ca_crt_end");
extern const uint8_t server_crt_start[] asm("_binary_server_crt_start");
extern const uint8_t server_crt_end[] asm("_binary_server_crt_end");
extern const uint8_t server_key_start[] asm("_binary_server_key_start");
extern const uint8_t server_key_end[] asm("_binary_server_key_end");

static const char *TAG = "web";

static esp_err_t ca_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/x-x509-ca-cert");
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"mi-wifi-bridge-ca.crt\"");
    // Arquivos de texto embutidos terminam com um byte nulo, que não é enviado.
    return httpd_resp_send(req, (const char *)ca_crt_start, ca_crt_end - ca_crt_start - 1);
}

// Permite conferir no navegador do celular se a CA foi aceita.
static esp_err_t root_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, "mi-wifi-bridge: certificado aceito.\n");
}

static void start_http(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_open_sockets = 2;
    cfg.lru_purge_enable = true;

    httpd_handle_t server = NULL;
    ESP_ERROR_CHECK(httpd_start(&server, &cfg));

    const httpd_uri_t ca = {.uri = "/ca.crt", .method = HTTP_GET, .handler = ca_handler};
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &ca));
}

static httpd_handle_t start_https(void)
{
    httpd_ssl_config_t cfg = HTTPD_SSL_CONFIG_DEFAULT();
    cfg.servercert = server_crt_start;
    cfg.servercert_len = server_crt_end - server_crt_start;
    cfg.prvtkey_pem = server_key_start;
    cfg.prvtkey_len = server_key_end - server_key_start;
    cfg.httpd.max_open_sockets = 2;  // cada sessão TLS custa dezenas de KB
    cfg.httpd.lru_purge_enable = true;

    httpd_handle_t server = NULL;
    ESP_ERROR_CHECK(httpd_ssl_start(&server, &cfg));

    const httpd_uri_t root = {.uri = "/", .method = HTTP_GET, .handler = root_handler};
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &root));
    return server;
}

httpd_handle_t web_server_start(void)
{
    start_http();
    httpd_handle_t https = start_https();
    ESP_LOGI(TAG, "http :80 e https :443 ativos, heap livre: %lu",
             (unsigned long)esp_get_free_heap_size());
    return https;
}
