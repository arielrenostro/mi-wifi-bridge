#include "ws_bridge.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "bt_bridge.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "proto_json.h"

#define TEXT_MAX 512        // limites do ADR
#define BINARY_MAX 1024
#define RECEIVE_MAX 4096    // acima disso a conexão é encerrada
#define TEXT_QUEUE_MAX 48                 // eventos pendentes
#define DATA_QUEUE_BYTES (8 * 1024)       // cerca de 0,7 s a 115200 baud
#define HEAP_RESERVE (16 * 1024)          // abaixo disso descarta dados para o Bluetooth não falhar
#define CLOSE_REPLACED 4000

static const char *TAG = "ws";

typedef struct item {
    struct item *next;
    httpd_ws_type_t type;
    uint16_t len;
    uint8_t data[];
} item_t;

static httpd_handle_t server;
static atomic_int client_fd = -1;
static atomic_bool overflowed;

// Fila de saída, em ordem. Dados consecutivos são agrupados em blocos de BINARY_MAX,
// então o limite é em bytes, independente do tamanho dos pacotes Bluetooth.
static SemaphoreHandle_t lock;
static TaskHandle_t sender;
static item_t *head;
static item_t *tail;
static size_t queued_data;
static size_t queued_texts;

static item_t *append(httpd_ws_type_t type, size_t capacity)
{
    item_t *item = malloc(sizeof(item_t) + capacity);
    if (!item) {
        return NULL;
    }
    *item = (item_t){.type = type};
    if (tail) {
        tail->next = item;
    } else {
        head = item;
    }
    tail = item;
    return item;
}

// Tudo que vai para o cliente passa por esta fila, o que preserva a ordem.
static bool enqueue(httpd_ws_type_t type, const void *data, size_t len)
{
    if (atomic_load(&client_fd) < 0) {
        return true;  // sem cliente: descarta
    }
    const uint8_t *bytes = data;
    bool ok = true;

    xSemaphoreTake(lock, portMAX_DELAY);
    if (type == HTTPD_WS_TYPE_TEXT) {
        item_t *item = queued_texts < TEXT_QUEUE_MAX ? append(type, len) : NULL;
        if (item) {
            memcpy(item->data, bytes, len);
            item->len = len;
            queued_texts++;
        }
        ok = item != NULL;
    } else if (queued_data + len > DATA_QUEUE_BYTES || esp_get_free_heap_size() < HEAP_RESERVE) {
        ok = false;
    } else {
        while (len) {
            item_t *item = tail;
            if (!item || item->type != type || item->len == BINARY_MAX) {
                item = append(type, BINARY_MAX);
                if (!item) {
                    ok = false;
                    break;
                }
            }
            size_t part = BINARY_MAX - item->len;
            if (part > len) {
                part = len;
            }
            memcpy(item->data + item->len, bytes, part);
            item->len += part;
            queued_data += part;
            bytes += part;
            len -= part;
        }
    }
    xSemaphoreGive(lock);
    xTaskNotifyGive(sender);
    return ok;
}

// Retira o primeiro item; depois disso nada mais é acrescentado a ele.
static item_t *dequeue(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    item_t *item = head;
    if (item) {
        head = item->next;
        if (!head) {
            tail = NULL;
        }
        if (item->type == HTTPD_WS_TYPE_TEXT) {
            queued_texts--;
        } else {
            queued_data -= item->len;
        }
    }
    xSemaphoreGive(lock);
    return item;
}

static void send_event(const bt_event_t *event)
{
    char json[PROTO_JSON_MAX];
    size_t len = proto_format(event, json);
    if (!enqueue(HTTPD_WS_TYPE_TEXT, json, len)) {
        ESP_LOGW(TAG, "fila cheia, evento descartado");
    }
}

static void send_error(const char *code, const char *message)
{
    const bt_event_t event = {.type = BT_EVENT_ERROR, .error_code = code, .error_message = message};
    send_event(&event);
}

static void on_bt_event(const bt_event_t *event)
{
    if (event->type == BT_EVENT_STATE) {
        ESP_LOGI(TAG, "estado: %s", bt_state_name(event->state));
    } else if (event->type == BT_EVENT_ERROR) {
        ESP_LOGW(TAG, "erro: %s", event->error_code);
    }
    send_event(event);
}

static void on_bt_data(const uint8_t *data, size_t len)
{
    if (!enqueue(HTTPD_WS_TYPE_BINARY, data, len)) {
        atomic_store(&overflowed, true);
    }
}

// ---------------------------------------------------------------- envio

static void send_frame(httpd_ws_type_t type, uint8_t *payload, size_t len)
{
    int fd = atomic_load(&client_fd);
    if (fd < 0 || httpd_ws_get_fd_info(server, fd) != HTTPD_WS_CLIENT_WEBSOCKET) {
        return;
    }
    httpd_ws_frame_t frame = {.final = true, .type = type, .payload = payload, .len = len};
    int64_t start = esp_timer_get_time();
    esp_err_t err = httpd_ws_send_data(server, fd, &frame);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "falha no envio (%s após %lld ms, errno %d, %u bytes, heap %lu, mínimo %lu, maior bloco %u)",
                 esp_err_to_name(err), (esp_timer_get_time() - start) / 1000, errno, (unsigned)len,
                 (unsigned long)esp_get_free_heap_size(), (unsigned long)esp_get_minimum_free_heap_size(),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        httpd_sess_trigger_close(server, fd);
    }
}

static void sender_task(void *arg)
{
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        item_t *item;
        while ((item = dequeue()) != NULL) {
            send_frame(item->type, item->data, item->len);
            free(item);
            if (atomic_exchange(&overflowed, false)) {
                send_error("buffer_overflow", "dados do dispositivo descartados");
            }
        }
    }
}

// ---------------------------------------------------------------- recepção

static const char *command_name(proto_type_t type)
{
    static const char *const names[] = {"scan", "connect", "disconnect", "forget", "get_state", "pair_reply"};
    return names[type];
}

static void on_text(const char *json, size_t len)
{
    proto_command_t command;
    if (len > TEXT_MAX) {
        send_error("frame_too_large", "comando acima de 512 bytes");
        return;
    }
    if (!proto_parse(json, len, &command)) {
        send_error("invalid_message", "comando inválido");
        return;
    }
    ESP_LOGI(TAG, "comando: %s", command_name(command.type));
    switch (command.type) {
    case PROTO_SCAN: bt_bridge_scan(); break;
    case PROTO_CONNECT: bt_bridge_connect(command.address); break;
    case PROTO_DISCONNECT: bt_bridge_disconnect(); break;
    case PROTO_FORGET: bt_bridge_forget(); break;
    case PROTO_GET_STATE: bt_bridge_get_state(); break;
    case PROTO_PAIR_REPLY: bt_bridge_pair_reply(command.accept, command.pin); break;
    }
}

static void on_binary(const uint8_t *data, size_t len)
{
    if (len > BINARY_MAX) {
        send_error("frame_too_large", "quadro de dados acima de 1024 bytes");
        return;
    }
    switch (bt_bridge_write(data, len)) {
    case BT_WRITE_OK:
        break;
    case BT_WRITE_NOT_CONNECTED:
        send_error("not_connected", "nenhum dispositivo conectado");
        break;
    case BT_WRITE_OVERFLOW:
        send_error("buffer_overflow", "o dispositivo não acompanha o envio");
        break;
    }
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    // O servidor atende em uma única tarefa, então o buffer pode ser estático.
    static uint8_t buffer[RECEIVE_MAX];
    httpd_ws_frame_t frame = {0};

    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);
    if (err != ESP_OK) {
        return err;
    }
    if (frame.len > sizeof(buffer)) {
        return ESP_FAIL;
    }
    if (frame.len > 0) {
        frame.payload = buffer;
        err = httpd_ws_recv_frame(req, &frame, frame.len);
        if (err != ESP_OK) {
            return err;
        }
    }
    // Um cliente já substituído não comanda mais a ponte.
    if (httpd_req_to_sockfd(req) != atomic_load(&client_fd)) {
        return ESP_OK;
    }
    if (frame.type == HTTPD_WS_TYPE_TEXT) {
        on_text((const char *)buffer, frame.len);
    } else if (frame.type == HTTPD_WS_TYPE_BINARY) {
        on_binary(buffer, frame.len);
    }
    return ESP_OK;
}

// Um cliente por vez: o novo substitui o anterior.
static esp_err_t on_client(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    int old = atomic_exchange(&client_fd, fd);
    // Sem Nagle: os quadros pequenos não esperam a confirmação do anterior.
    int no_delay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof(no_delay));
    if (old >= 0 && old != fd && httpd_ws_get_fd_info(server, old) == HTTPD_WS_CLIENT_WEBSOCKET) {
        uint8_t code[2] = {CLOSE_REPLACED >> 8, CLOSE_REPLACED & 0xFF};
        httpd_ws_frame_t close = {.final = true, .type = HTTPD_WS_TYPE_CLOSE, .payload = code, .len = sizeof(code)};
        httpd_ws_send_frame_async(server, old, &close);
        httpd_sess_trigger_close(server, old);
    }
    ESP_LOGI(TAG, "cliente conectado, heap livre: %lu", (unsigned long)esp_get_free_heap_size());
    bt_bridge_get_state();  // envia o estado (e o pareamento pendente)
    return ESP_OK;
}

void ws_bridge_start(httpd_handle_t handle)
{
    server = handle;
    lock = xSemaphoreCreateMutex();
    configASSERT(lock);
    configASSERT(xTaskCreate(sender_task, "ws_send", 4096, NULL, 5, &sender) == pdPASS);
    bt_bridge_start(on_bt_event, on_bt_data);

    const httpd_uri_t ws = {
        .uri = "/ws",
        .method = HTTP_GET,
        .handler = ws_handler,
        .is_websocket = true,
        .ws_post_handshake_cb = on_client,
    };
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &ws));
}
