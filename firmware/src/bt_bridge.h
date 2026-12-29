#pragma once

// Conexão Bluetooth Clássico (SPP). Estados, eventos e erros seguem docs/adr/0001.
// Os comandos são assíncronos e podem ser chamados de qualquer tarefa.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BT_NAME_MAX 64
#define BT_PIN_MAX 16

typedef enum {
    BT_STATE_IDLE,
    BT_STATE_SCANNING,
    BT_STATE_CONNECTING,
    BT_STATE_PAIRING,
    BT_STATE_CONNECTED,
    BT_STATE_RECONNECTING,
} bt_state_t;

typedef enum {
    BT_PAIR_CONFIRM,
    BT_PAIR_PASSKEY_DISPLAY,
    BT_PAIR_PASSKEY_ENTRY,
    BT_PAIR_PIN,
} bt_pair_kind_t;

typedef enum {
    BT_EVENT_STATE,
    BT_EVENT_SCAN_RESULT,
    BT_EVENT_SCAN_DONE,
    BT_EVENT_PAIR_REQUEST,
    BT_EVENT_ERROR,
} bt_event_type_t;

typedef struct {
    bt_event_type_t type;
    // STATE, SCAN_RESULT, PAIR_REQUEST
    bool has_device;
    uint8_t address[6];
    char name[BT_NAME_MAX];
    // STATE
    bt_state_t state;
    uint32_t retry_in_ms;
    // SCAN_RESULT (0 = desconhecido)
    int8_t rssi;
    // PAIR_REQUEST
    bt_pair_kind_t pair_kind;
    bool has_code;
    uint32_t code;
    uint32_t timeout_ms;
    // ERROR
    const char *error_code;
    const char *error_message;
} bt_event_t;

// O ouvinte é chamado na tarefa da ponte; o de dados, na tarefa do Bluetooth. Nenhum deve bloquear.
typedef void (*bt_listener_t)(const bt_event_t *event);

typedef void (*bt_data_listener_t)(const uint8_t *data, size_t len);

typedef enum {
    BT_WRITE_OK,
    BT_WRITE_NOT_CONNECTED,
    BT_WRITE_OVERFLOW,
} bt_write_result_t;

void bt_bridge_start(bt_listener_t listener, bt_data_listener_t data_listener);

// Envia bytes ao dispositivo, em ordem. Só uma tarefa pode chamar; pode bloquear até 500 ms.
bt_write_result_t bt_bridge_write(const uint8_t *data, size_t len);

void bt_bridge_scan(void);
void bt_bridge_connect(const uint8_t address[6]);
void bt_bridge_disconnect(void);
void bt_bridge_forget(void);
void bt_bridge_pair_reply(bool accept, const char *pin);  // pin pode ser NULL
void bt_bridge_get_state(void);

const char *bt_state_name(bt_state_t state);
