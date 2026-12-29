#include "bt_bridge.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_log.h"
#include "esp_spp_api.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "nvs.h"

#define CONNECT_TIMEOUT_MS 30000
#define PAIR_TIMEOUT_MS 60000
#define RETRY_MAX_MS 30000
#define SCAN_CACHE_SIZE 24
#define TX_BUFFER_SIZE (8 * 1024)
#define TX_CHUNK 990  // payload de um pacote SPP
#define NVS_NAMESPACE "bridge"
#define NVS_KEY "peer"

static const char *TAG = "bt";

// Toda a lógica roda em uma única tarefa; comandos e callbacks só enfileiram mensagens.
typedef enum {
    MSG_CMD_SCAN,
    MSG_CMD_CONNECT,
    MSG_CMD_DISCONNECT,
    MSG_CMD_FORGET,
    MSG_CMD_PAIR_REPLY,
    MSG_CMD_GET_STATE,
    MSG_READY,
    MSG_SCAN_RESULT,
    MSG_SCAN_STOPPED,
    MSG_SDP_DONE,
    MSG_CONNECT_FAILED,
    MSG_OPENED,
    MSG_CLOSED,
    MSG_PAIR_REQUEST,
    MSG_AUTH_DONE,
} msg_type_t;

typedef struct {
    msg_type_t type;
    uint8_t address[6];
    bool ok;  // aceite do usuário ou sucesso da operação
    char text[BT_NAME_MAX];  // nome ou PIN
    int8_t rssi;
    uint8_t scn;
    uint32_t handle;
    uint32_t code;
    bt_pair_kind_t kind;
} msg_t;

typedef struct {
    uint8_t address[6];
    char name[BT_NAME_MAX];
    uint8_t auto_connect;
} peer_t;

static QueueHandle_t queue;
static bt_listener_t listener;
static bt_data_listener_t data_listener;

// Caminho dos dados até o dispositivo, lido por outras tarefas.
static StreamBufferHandle_t tx_stream;
static SemaphoreHandle_t write_done;
static _Atomic uint32_t live_handle;  // 0 = sem conexão
static atomic_bool congested;
static bt_event_t last_pair_request;

static bt_state_t state = BT_STATE_IDLE;
static int64_t deadline_us;  // 0 = sem prazo; o significado depende do estado
static uint32_t retry_delay_ms;

static peer_t peer;    // dispositivo salvo
static bool has_peer;
static peer_t target;  // dispositivo da tentativa ou conexão atual

static bool attempting;       // há uma tentativa de conexão em andamento
static bool retrying;         // a tentativa atual é uma reconexão
static bool sdp_in_flight;    // consulta de serviços ainda sem resposta
static bool sdp_restart;      // a consulta pendente é de uma tentativa abandonada
static uint32_t spp_handle;   // 0 = sem conexão
static bt_pair_kind_t pair_kind;

static peer_t scan_cache[SCAN_CACHE_SIZE];
static size_t scan_count;

const char *bt_state_name(bt_state_t value)
{
    static const char *const names[] = {"idle", "scanning", "connecting", "pairing", "connected", "reconnecting"};
    return names[value];
}

static bool same_address(const uint8_t *a, const uint8_t *b)
{
    return memcmp(a, b, 6) == 0;
}

// ---------------------------------------------------------------- eventos

static void set_handle(uint32_t handle)
{
    spp_handle = handle;
    atomic_store(&live_handle, handle);
    atomic_store(&congested, false);
}

static void event_set_device(bt_event_t *event, const peer_t *device)
{
    event->has_device = true;
    memcpy(event->address, device->address, 6);
    strlcpy(event->name, device->name, sizeof(event->name));
}

static void emit_state(void)
{
    bt_event_t event = {.type = BT_EVENT_STATE, .state = state};
    if (state == BT_STATE_CONNECTING || state == BT_STATE_PAIRING || state == BT_STATE_CONNECTED ||
        state == BT_STATE_RECONNECTING) {
        event_set_device(&event, &target);
    }
    if (state == BT_STATE_RECONNECTING && deadline_us) {
        int64_t left = (deadline_us - esp_timer_get_time()) / 1000;
        event.retry_in_ms = left > 0 ? (uint32_t)left : 0;
    }
    listener(&event);
}

static void emit_error(const char *code, const char *message)
{
    bt_event_t event = {.type = BT_EVENT_ERROR, .error_code = code, .error_message = message};
    listener(&event);
}

static void set_state(bt_state_t next, uint32_t timeout_ms)
{
    state = next;
    deadline_us = timeout_ms ? esp_timer_get_time() + (int64_t)timeout_ms * 1000 : 0;
    emit_state();
}

// ---------------------------------------------------------------- NVS

static void peer_load(void)
{
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    size_t size = sizeof(peer);
    has_peer = nvs_get_blob(nvs, NVS_KEY, &peer, &size) == ESP_OK && size == sizeof(peer);
    peer.name[sizeof(peer.name) - 1] = '\0';
    nvs_close(nvs);
}

static void peer_store(void)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = has_peer ? nvs_set_blob(nvs, NVS_KEY, &peer, sizeof(peer)) : nvs_erase_key(nvs, NVS_KEY);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        emit_error("internal", "falha ao salvar o dispositivo");
    }
}

// ---------------------------------------------------------------- conexão

static void schedule_retry(void)
{
    retry_delay_ms = retry_delay_ms ? retry_delay_ms * 2 : 1000;
    if (retry_delay_ms > RETRY_MAX_MS) {
        retry_delay_ms = RETRY_MAX_MS;
    }
    set_state(BT_STATE_RECONNECTING, retry_delay_ms);
}

static void attempt_failed(const char *code, const char *message)
{
    attempting = false;
    if (spp_handle) {
        esp_spp_disconnect(spp_handle);
        set_handle(0);
    }
    emit_error(code, message);
    if (retrying) {
        schedule_retry();
    } else {
        set_state(BT_STATE_IDLE, 0);
    }
}

static void start_attempt(void)
{
    attempting = true;
    set_state(BT_STATE_CONNECTING, CONNECT_TIMEOUT_MS);

    if (sdp_in_flight) {
        sdp_restart = true;  // recomeça quando a consulta anterior responder
        return;
    }
    if (esp_spp_start_discovery(target.address) != ESP_OK) {
        attempt_failed("connect_failed", "não foi possível consultar o dispositivo");
        return;
    }
    sdp_in_flight = true;
}

// Encerra o que houver e deixa de reconectar.
static void stop_connection(void)
{
    attempting = false;
    retrying = false;
    sdp_restart = false;
    retry_delay_ms = 0;
    if (spp_handle) {
        esp_spp_disconnect(spp_handle);
        set_handle(0);
    }
}

static void pairing_abort(const char *code, const char *message)
{
    switch (pair_kind) {
    case BT_PAIR_CONFIRM:
    case BT_PAIR_PASSKEY_DISPLAY:
        esp_bt_gap_ssp_confirm_reply(target.address, false);
        break;
    case BT_PAIR_PASSKEY_ENTRY:
        esp_bt_gap_ssp_passkey_reply(target.address, false, 0);
        break;
    case BT_PAIR_PIN: {
        esp_bt_pin_code_t empty = {0};
        esp_bt_gap_pin_reply(target.address, false, 0, empty);
        break;
    }
    }
    attempt_failed(code, message);
}

static void on_pair_reply(const msg_t *msg)
{
    if (state != BT_STATE_PAIRING) {
        emit_error("invalid_state", "não há pareamento pendente");
        return;
    }
    if (!msg->ok) {
        pairing_abort("pairing_rejected", "pareamento recusado");
        return;
    }

    size_t len = strlen(msg->text);
    switch (pair_kind) {
    case BT_PAIR_CONFIRM:
        esp_bt_gap_ssp_confirm_reply(target.address, true);
        break;
    case BT_PAIR_PASSKEY_DISPLAY:
        emit_error("invalid_state", "digite o código no dispositivo ou cancele");
        return;
    case BT_PAIR_PASSKEY_ENTRY:
        if (len == 0 || len > 6 || strspn(msg->text, "0123456789") != len) {
            emit_error("invalid_message", "o código tem de 1 a 6 dígitos");
            return;
        }
        esp_bt_gap_ssp_passkey_reply(target.address, true, strtoul(msg->text, NULL, 10));
        break;
    case BT_PAIR_PIN: {
        if (len == 0 || len > BT_PIN_MAX) {
            emit_error("invalid_message", "o PIN tem de 1 a 16 caracteres");
            return;
        }
        esp_bt_pin_code_t pin = {0};
        memcpy(pin, msg->text, len);
        esp_bt_gap_pin_reply(target.address, true, len, pin);
        break;
    }
    }
    set_state(BT_STATE_CONNECTING, CONNECT_TIMEOUT_MS);
}

static void on_pair_request(const msg_t *msg)
{
    bool expected = attempting && same_address(msg->address, target.address);
    pair_kind = msg->kind;
    if (!expected) {
        // Pedido de outro dispositivo ou de uma tentativa abandonada: recusa.
        uint8_t address[6];
        memcpy(address, msg->address, 6);
        if (msg->kind == BT_PAIR_PIN) {
            esp_bt_pin_code_t empty = {0};
            esp_bt_gap_pin_reply(address, false, 0, empty);
        } else if (msg->kind == BT_PAIR_PASSKEY_ENTRY) {
            esp_bt_gap_ssp_passkey_reply(address, false, 0);
        } else {
            esp_bt_gap_ssp_confirm_reply(address, false);
        }
        return;
    }

    set_state(BT_STATE_PAIRING, PAIR_TIMEOUT_MS);
    bt_event_t event = {
        .type = BT_EVENT_PAIR_REQUEST,
        .pair_kind = msg->kind,
        .has_code = msg->kind == BT_PAIR_CONFIRM || msg->kind == BT_PAIR_PASSKEY_DISPLAY,
        .code = msg->code,
        .timeout_ms = PAIR_TIMEOUT_MS,
    };
    event_set_device(&event, &target);
    last_pair_request = event;
    listener(&event);
}

// ---------------------------------------------------------------- busca

static peer_t *cache_find(const uint8_t *address)
{
    for (size_t i = 0; i < scan_count; i++) {
        if (same_address(scan_cache[i].address, address)) {
            return &scan_cache[i];
        }
    }
    return NULL;
}

static void on_scan_result(const msg_t *msg)
{
    if (state != BT_STATE_SCANNING) {
        return;
    }
    peer_t *known = cache_find(msg->address);
    // Informa cada dispositivo uma vez, e de novo se o nome aparecer depois.
    if (known && (known->name[0] || !msg->text[0])) {
        return;
    }
    if (!known && scan_count < SCAN_CACHE_SIZE) {
        known = &scan_cache[scan_count++];
        memcpy(known->address, msg->address, 6);
    }
    if (known) {
        strlcpy(known->name, msg->text, sizeof(known->name));
    }

    bt_event_t event = {.type = BT_EVENT_SCAN_RESULT, .has_device = true, .rssi = msg->rssi};
    memcpy(event.address, msg->address, 6);
    strlcpy(event.name, msg->text, sizeof(event.name));
    listener(&event);
}

// ---------------------------------------------------------------- mensagens

static void on_connect(const msg_t *msg)
{
    if (state != BT_STATE_IDLE) {
        emit_error("invalid_state", "desconecte antes de conectar");
        return;
    }
    memset(&target, 0, sizeof(target));
    memcpy(target.address, msg->address, 6);
    peer_t *known = cache_find(msg->address);
    if (known) {
        strlcpy(target.name, known->name, sizeof(target.name));
    } else if (has_peer && same_address(peer.address, msg->address)) {
        strlcpy(target.name, peer.name, sizeof(target.name));
    }
    retrying = false;
    retry_delay_ms = 0;
    start_attempt();
}

static void handle(const msg_t *msg)
{
    switch (msg->type) {
    case MSG_READY:
        if (has_peer && peer.auto_connect) {
            target = peer;
            retrying = true;
            schedule_retry();
        } else {
            emit_state();
        }
        break;

    case MSG_CMD_GET_STATE:
        emit_state();
        if (state == BT_STATE_PAIRING) {
            bt_event_t event = last_pair_request;
            int64_t left = (deadline_us - esp_timer_get_time()) / 1000;
            event.timeout_ms = left > 0 ? (uint32_t)left : 0;
            listener(&event);
        }
        break;

    case MSG_CMD_SCAN:
        if (state != BT_STATE_IDLE) {
            emit_error("invalid_state", "busca só sem dispositivo conectado");
        } else if (esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 10, 0) != ESP_OK) {
            emit_error("scan_failed", "não foi possível iniciar a busca");
        } else {
            scan_count = 0;
            memset(scan_cache, 0, sizeof(scan_cache));
            set_state(BT_STATE_SCANNING, 0);
        }
        break;

    case MSG_SCAN_RESULT:
        on_scan_result(msg);
        break;

    case MSG_SCAN_STOPPED:
        if (state == BT_STATE_SCANNING) {
            bt_event_t event = {.type = BT_EVENT_SCAN_DONE};
            listener(&event);
            set_state(BT_STATE_IDLE, 0);
        }
        break;

    case MSG_CMD_CONNECT:
        on_connect(msg);
        break;

    case MSG_CMD_DISCONNECT:
        if (state == BT_STATE_IDLE || state == BT_STATE_SCANNING) {
            emit_error("invalid_state", "não há conexão para encerrar");
            break;
        }
        if (state == BT_STATE_PAIRING) {
            retrying = false;
            pairing_abort("pairing_rejected", "pareamento cancelado");
        }
        stop_connection();
        if (has_peer) {
            peer.auto_connect = 0;
            peer_store();
        }
        set_state(BT_STATE_IDLE, 0);
        break;

    case MSG_CMD_FORGET:
        if (state == BT_STATE_SCANNING) {
            esp_bt_gap_cancel_discovery();
        }
        stop_connection();
        if (has_peer) {
            esp_bt_gap_remove_bond_device(peer.address);
            has_peer = false;
            memset(&peer, 0, sizeof(peer));
            peer_store();
        }
        set_state(BT_STATE_IDLE, 0);
        break;

    case MSG_CMD_PAIR_REPLY:
        on_pair_reply(msg);
        break;

    case MSG_PAIR_REQUEST:
        on_pair_request(msg);
        break;

    case MSG_AUTH_DONE:
        if (attempting && same_address(msg->address, target.address)) {
            if (!msg->ok) {
                attempt_failed("pairing_failed", "o dispositivo recusou o pareamento");
            } else {
                if (msg->text[0]) {
                    strlcpy(target.name, msg->text, sizeof(target.name));
                }
                if (state == BT_STATE_PAIRING) {
                    set_state(BT_STATE_CONNECTING, CONNECT_TIMEOUT_MS);
                }
            }
        }
        break;

    case MSG_SDP_DONE:
        sdp_in_flight = false;
        if (sdp_restart) {
            sdp_restart = false;
            start_attempt();
        } else if (attempting) {
            if (!msg->ok) {
                attempt_failed("spp_not_found", "dispositivo sem resposta ou sem porta serial (SPP)");
            // Sem exigência local de autenticação, de propósito: quando é o ESP32 que a pede,
            // o ESP-IDF negocia "sem vínculo" e a chave não fica salva. Quem exige
            // pareamento é o outro dispositivo, e o pedido chega pelos mesmos eventos.
            } else if (esp_spp_connect(ESP_SPP_SEC_NONE, ESP_SPP_ROLE_MASTER, msg->scn,
                                       target.address) != ESP_OK) {
                attempt_failed("connect_failed", "não foi possível conectar");
            }
        }
        break;

    case MSG_CONNECT_FAILED:
        if (attempting) {
            attempt_failed("connect_failed", "não foi possível conectar");
        }
        break;

    case MSG_OPENED:
        if (!attempting || !same_address(msg->address, target.address)) {
            esp_spp_disconnect(msg->handle);  // tentativa abandonada
            break;
        }
        attempting = false;
        retrying = false;
        retry_delay_ms = 0;
        set_handle(msg->handle);
        target.auto_connect = 1;
        peer = target;
        has_peer = true;
        peer_store();
        set_state(BT_STATE_CONNECTED, 0);
        break;

    case MSG_CLOSED:
        if (spp_handle && msg->handle == spp_handle) {
            set_handle(0);
            retrying = true;
            schedule_retry();
        } else if (attempting && !spp_handle) {
            attempt_failed("connect_failed", "conexão encerrada pelo dispositivo");
        }
        break;
    }
}

static void on_deadline(void)
{
    deadline_us = 0;
    if (state == BT_STATE_RECONNECTING) {
        start_attempt();
    } else if (state == BT_STATE_CONNECTING) {
        attempt_failed("connect_failed", "tempo esgotado");
    } else if (state == BT_STATE_PAIRING) {
        pairing_abort("pairing_timeout", "sem resposta ao pareamento");
    }
}

static void bridge_task(void *arg)
{
    msg_t msg;
    while (true) {
        TickType_t wait = portMAX_DELAY;
        if (deadline_us) {
            int64_t left_ms = (deadline_us - esp_timer_get_time()) / 1000;
            wait = left_ms > 0 ? pdMS_TO_TICKS(left_ms) + 1 : 0;
        }
        if (xQueueReceive(queue, &msg, wait) == pdTRUE) {
            handle(&msg);
        }
        if (deadline_us && esp_timer_get_time() >= deadline_us) {
            on_deadline();
        }
    }
}

// ---------------------------------------------------------------- callbacks

static void post(const msg_t *msg)
{
    if (xQueueSend(queue, msg, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGW(TAG, "fila cheia, mensagem %d descartada", msg->type);
    }
}

// Nome vindo da busca: propriedade direta ou dados EIR.
static void read_name(char *out, size_t size, const uint8_t *value, size_t len)
{
    if (len >= size) {
        len = size - 1;
    }
    memcpy(out, value, len);
    out[len] = '\0';
}

static void gap_callback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    msg_t msg = {0};
    switch (event) {
    case ESP_BT_GAP_DISC_RES_EVT:
        msg.type = MSG_SCAN_RESULT;
        memcpy(msg.address, param->disc_res.bda, 6);
        for (int i = 0; i < param->disc_res.num_prop; i++) {
            esp_bt_gap_dev_prop_t *prop = &param->disc_res.prop[i];
            if (prop->type == ESP_BT_GAP_DEV_PROP_RSSI) {
                msg.rssi = *(int8_t *)prop->val;
            } else if (prop->type == ESP_BT_GAP_DEV_PROP_BDNAME) {
                read_name(msg.text, sizeof(msg.text), prop->val, prop->len);
            } else if (prop->type == ESP_BT_GAP_DEV_PROP_EIR && !msg.text[0]) {
                uint8_t len = 0;
                uint8_t *name = esp_bt_gap_resolve_eir_data(prop->val, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &len);
                if (!name) {
                    name = esp_bt_gap_resolve_eir_data(prop->val, ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME, &len);
                }
                if (name) {
                    read_name(msg.text, sizeof(msg.text), name, len);
                }
            }
        }
        break;
    case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
        if (param->disc_st_chg.state != ESP_BT_GAP_DISCOVERY_STOPPED) {
            return;
        }
        msg.type = MSG_SCAN_STOPPED;
        break;
    case ESP_BT_GAP_PIN_REQ_EVT:
        msg.type = MSG_PAIR_REQUEST;
        msg.kind = BT_PAIR_PIN;
        memcpy(msg.address, param->pin_req.bda, 6);
        break;
    case ESP_BT_GAP_CFM_REQ_EVT:
        msg.type = MSG_PAIR_REQUEST;
        msg.kind = BT_PAIR_CONFIRM;
        msg.code = param->cfm_req.num_val;
        memcpy(msg.address, param->cfm_req.bda, 6);
        break;
    case ESP_BT_GAP_KEY_NOTIF_EVT:
        msg.type = MSG_PAIR_REQUEST;
        msg.kind = BT_PAIR_PASSKEY_DISPLAY;
        msg.code = param->key_notif.passkey;
        memcpy(msg.address, param->key_notif.bda, 6);
        break;
    case ESP_BT_GAP_KEY_REQ_EVT:
        msg.type = MSG_PAIR_REQUEST;
        msg.kind = BT_PAIR_PASSKEY_ENTRY;
        memcpy(msg.address, param->key_req.bda, 6);
        break;
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        msg.type = MSG_AUTH_DONE;
        msg.ok = param->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS;
        ESP_LOGI(TAG, "autenticação: status %d, chave tipo %d", param->auth_cmpl.stat, param->auth_cmpl.lk_type);
        memcpy(msg.address, param->auth_cmpl.bda, 6);
        if (msg.ok) {
            strlcpy(msg.text, (const char *)param->auth_cmpl.device_name, sizeof(msg.text));
        }
        break;
    default:
        return;
    }
    post(&msg);
}

static void spp_callback(esp_spp_cb_event_t event, esp_spp_cb_param_t *param)
{
    msg_t msg = {0};
    switch (event) {
    case ESP_SPP_INIT_EVT:
        if (param->init.status != ESP_SPP_SUCCESS) {
            ESP_LOGE(TAG, "falha ao iniciar o SPP: %d", param->init.status);
            return;
        }
        msg.type = MSG_READY;
        break;
    case ESP_SPP_DISCOVERY_COMP_EVT:
        msg.type = MSG_SDP_DONE;
        msg.ok = param->disc_comp.status == ESP_SPP_SUCCESS && param->disc_comp.scn_num > 0;
        msg.scn = msg.ok ? param->disc_comp.scn[0] : 0;
        for (int i = 0; msg.ok && i < param->disc_comp.scn_num; i++) {
            ESP_LOGI(TAG, "canal SPP %d: %s", param->disc_comp.scn[i], param->disc_comp.service_name[i]);
        }
        break;
    case ESP_SPP_CL_INIT_EVT:
        if (param->cl_init.status == ESP_SPP_SUCCESS) {
            return;
        }
        msg.type = MSG_CONNECT_FAILED;
        break;
    case ESP_SPP_OPEN_EVT:
        if (param->open.status == ESP_SPP_SUCCESS) {
            msg.type = MSG_OPENED;
            msg.handle = param->open.handle;
            memcpy(msg.address, param->open.rem_bda, 6);
        } else {
            msg.type = MSG_CONNECT_FAILED;
        }
        break;
    case ESP_SPP_WRITE_EVT:
        atomic_store(&congested, param->write.cong);
        xSemaphoreGive(write_done);
        return;
    case ESP_SPP_CONG_EVT:
        atomic_store(&congested, param->cong.cong);
        return;
    case ESP_SPP_CLOSE_EVT:
        xSemaphoreGive(write_done);
        msg.type = MSG_CLOSED;
        msg.handle = param->close.handle;
        break;
    case ESP_SPP_DATA_IND_EVT:
        data_listener(param->data_ind.data, param->data_ind.len);
        return;
    default:
        return;
    }
    post(&msg);
}

// ---------------------------------------------------------------- dados

// Esvazia o buffer de saída respeitando o congestionamento do SPP.
static void writer_task(void *arg)
{
    static uint8_t chunk[TX_CHUNK];
    while (true) {
        size_t len = xStreamBufferReceive(tx_stream, chunk, sizeof(chunk), portMAX_DELAY);
        // Cada gravação espera a confirmação do SPP, então junta o que chegar em até 20 ms.
        TickType_t start = xTaskGetTickCount();
        while (len && len < sizeof(chunk) && xTaskGetTickCount() - start < pdMS_TO_TICKS(20)) {
            len += xStreamBufferReceive(tx_stream, chunk + len, sizeof(chunk) - len, pdMS_TO_TICKS(10));
        }
        uint32_t handle = atomic_load(&live_handle);
        if (!len || !handle) {
            continue;  // conexão caiu: descarta
        }
        while (atomic_load(&congested) && atomic_load(&live_handle) == handle) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (atomic_load(&live_handle) != handle) {
            continue;
        }
        xSemaphoreTake(write_done, 0);
        if (esp_spp_write(handle, len, chunk) == ESP_OK) {
            xSemaphoreTake(write_done, pdMS_TO_TICKS(5000));
        }
    }
}

bt_write_result_t bt_bridge_write(const uint8_t *data, size_t len)
{
    if (!atomic_load(&live_handle)) {
        return BT_WRITE_NOT_CONNECTED;
    }
    size_t sent = xStreamBufferSend(tx_stream, data, len, pdMS_TO_TICKS(500));
    return sent == len ? BT_WRITE_OK : BT_WRITE_OVERFLOW;
}

// ---------------------------------------------------------------- API

void bt_bridge_start(bt_listener_t callback, bt_data_listener_t data_callback)
{
    listener = callback;
    data_listener = data_callback;
    tx_stream = xStreamBufferCreate(TX_BUFFER_SIZE, 1);
    write_done = xSemaphoreCreateBinary();
    configASSERT(tx_stream && write_done);
    configASSERT(xTaskCreate(writer_task, "bt_write", 3072, NULL, 5, NULL) == pdPASS);
    queue = xQueueCreate(16, sizeof(msg_t));
    configASSERT(queue);
    peer_load();
    configASSERT(xTaskCreate(bridge_task, "bt_bridge", 4096, NULL, 5, NULL) == pdPASS);

    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_BLE));
    esp_bt_controller_config_t controller = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&controller));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT));
    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    ESP_ERROR_CHECK(esp_bt_gap_register_callback(gap_callback));
    ESP_ERROR_CHECK(esp_spp_register_callback(spp_callback));

    esp_bt_io_cap_t io_cap = ESP_BT_IO_CAP_IO;
    ESP_ERROR_CHECK(esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &io_cap, sizeof(io_cap)));
    esp_bt_pin_code_t no_pin = {0};
    ESP_ERROR_CHECK(esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_VARIABLE, 0, no_pin));
    ESP_ERROR_CHECK(esp_bt_gap_set_device_name("mi-wifi-bridge"));
    // O ESP32 só inicia conexões: não precisa ser encontrado nem aceitar chamadas.
    ESP_ERROR_CHECK(esp_bt_gap_set_scan_mode(ESP_BT_NON_CONNECTABLE, ESP_BT_NON_DISCOVERABLE));

    const esp_spp_cfg_t spp = {.mode = ESP_SPP_MODE_CB};
    ESP_ERROR_CHECK(esp_spp_enhanced_init(&spp));
}

static void post_command(msg_type_t type)
{
    const msg_t msg = {.type = type};
    post(&msg);
}

void bt_bridge_scan(void) { post_command(MSG_CMD_SCAN); }
void bt_bridge_disconnect(void) { post_command(MSG_CMD_DISCONNECT); }
void bt_bridge_forget(void) { post_command(MSG_CMD_FORGET); }
void bt_bridge_get_state(void) { post_command(MSG_CMD_GET_STATE); }

void bt_bridge_connect(const uint8_t address[6])
{
    msg_t msg = {.type = MSG_CMD_CONNECT};
    memcpy(msg.address, address, 6);
    post(&msg);
}

void bt_bridge_pair_reply(bool accept, const char *pin)
{
    msg_t msg = {.type = MSG_CMD_PAIR_REPLY, .ok = accept};
    // Um PIN longo demais é truncado aqui, mas ainda fica maior que o limite e é recusado.
    strlcpy(msg.text, pin ? pin : "", sizeof(msg.text));
    post(&msg);
}
