#pragma once

// JSON do protocolo WebSocket (docs/adr/0001).

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bt_bridge.h"

#define PROTO_JSON_MAX 768

typedef enum {
    PROTO_SCAN,
    PROTO_CONNECT,
    PROTO_DISCONNECT,
    PROTO_FORGET,
    PROTO_GET_STATE,
    PROTO_PAIR_REPLY,
} proto_type_t;

typedef struct {
    proto_type_t type;
    uint8_t address[6];          // PROTO_CONNECT
    bool accept;                 // PROTO_PAIR_REPLY
    char pin[BT_PIN_MAX + 1];    // PROTO_PAIR_REPLY, vazio se ausente
} proto_command_t;

// Devolve false para JSON inválido, type desconhecido ou campos fora do schema.
bool proto_parse(const char *json, size_t len, proto_command_t *command);

// Escreve o evento em out (PROTO_JSON_MAX bytes) e devolve o tamanho.
size_t proto_format(const bt_event_t *event, char *out);
