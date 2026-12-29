# ADR 0001: Protocolo WebSocket entre o ESP32 e o frontend

- **Status:** Proposto
- **Data:** 2026-12-29

## Contexto

O frontend, desenvolvido em outro projeto, controla a ponte (busca, conexão, pareamento) e troca dados com o dispositivo Bluetooth. Este ADR é o contrato entre os dois. O ESP32 tem pouca RAM e atende um cliente por vez. Os dados do dispositivo não são interpretados e podem conter qualquer byte.

## Decisão

Um único WebSocket em `wss://192.168.4.1/ws`:

- **Quadros de texto:** mensagens de controle em JSON (UTF-8), sempre com o campo `type`. Máximo de 512 bytes.
- **Quadros binários:** dados do dispositivo, sem envelope e sem alteração. Máximo de 1024 bytes por quadro. A divisão em quadros não tem significado: o receptor deve tratar os dados como um fluxo contínuo.

A versão do protocolo é `1`, informada em toda mensagem `state`.

## Alternativas consideradas

| Alternativa | Por que não |
|---|---|
| Tudo em JSON, com dados em base64 | Cerca de 33% a mais de tráfego e mais uso de memória |
| Dois WebSockets (controle e dados) | Cada conexão TLS consome RAM, e a ordem entre os canais se perde |
| REST para controle e WebSocket para dados | O ESP32 precisa avisar o frontend (estado, pareamento, erros) sem ser consultado |
| Protocolo binário próprio (ou CBOR/Protobuf) | Mais difícil de depurar, sem ganho relevante no volume de controle |

## Estados

```mermaid
stateDiagram-v2
    [*] --> idle
    [*] --> reconnecting: há dispositivo salvo
    idle --> scanning: scan
    scanning --> idle: scan_done
    idle --> connecting: connect
    connecting --> pairing: pair_request
    pairing --> connecting: pair_reply aceito
    pairing --> idle: recusa ou tempo esgotado
    connecting --> connected
    connecting --> idle: falha
    connected --> reconnecting: queda
    reconnecting --> connecting: nova tentativa
    connected --> idle: disconnect ou forget
    reconnecting --> idle: disconnect ou forget
```

Uma falha em uma tentativa de reconexão volta para `reconnecting`, e não para `idle`.

| Comando | Estados em que é aceito |
|---|---|
| `scan` | `idle` |
| `connect` | `idle` |
| `pair_reply` | `pairing` |
| `disconnect` | `connecting`, `pairing`, `connected`, `reconnecting` |
| `forget`, `get_state` | todos |

Fora desses estados, o ESP32 responde `error` com o código `invalid_state`.

## Schema: frontend → ESP32

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "title": "Comandos",
  "oneOf": [
    { "$ref": "#/$defs/simple" },
    { "$ref": "#/$defs/connect" },
    { "$ref": "#/$defs/pair_reply" }
  ],
  "$defs": {
    "address": { "type": "string", "pattern": "^([0-9A-F]{2}:){5}[0-9A-F]{2}$" },
    "simple": {
      "type": "object",
      "properties": {
        "type": { "enum": ["scan", "disconnect", "forget", "get_state"] }
      },
      "required": ["type"],
      "additionalProperties": false
    },
    "connect": {
      "type": "object",
      "properties": {
        "type": { "const": "connect" },
        "address": { "$ref": "#/$defs/address" }
      },
      "required": ["type", "address"],
      "additionalProperties": false
    },
    "pair_reply": {
      "type": "object",
      "properties": {
        "type": { "const": "pair_reply" },
        "accept": { "type": "boolean" },
        "pin": { "type": "string", "minLength": 1, "maxLength": 16 }
      },
      "required": ["type", "accept"],
      "additionalProperties": false
    }
  }
}
```

`pin` é obrigatório quando `accept` é `true` e o pedido foi `pin` ou `passkey_entry`. Em `passkey_entry`, contém apenas dígitos (até 6).

## Schema: ESP32 → frontend

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "title": "Eventos",
  "oneOf": [
    { "$ref": "#/$defs/state" },
    { "$ref": "#/$defs/scan_result" },
    { "$ref": "#/$defs/scan_done" },
    { "$ref": "#/$defs/pair_request" },
    { "$ref": "#/$defs/error" }
  ],
  "$defs": {
    "address": { "type": "string", "pattern": "^([0-9A-F]{2}:){5}[0-9A-F]{2}$" },
    "device": {
      "type": "object",
      "properties": {
        "address": { "$ref": "#/$defs/address" },
        "name": { "type": "string" }
      },
      "required": ["address"]
    },
    "state": {
      "type": "object",
      "properties": {
        "type": { "const": "state" },
        "version": { "const": 1 },
        "state": {
          "enum": ["idle", "scanning", "connecting", "pairing", "connected", "reconnecting"]
        },
        "device": { "$ref": "#/$defs/device" },
        "retry_in_ms": { "type": "integer", "minimum": 0 }
      },
      "required": ["type", "version", "state"]
    },
    "scan_result": {
      "type": "object",
      "properties": {
        "type": { "const": "scan_result" },
        "address": { "$ref": "#/$defs/address" },
        "name": { "type": "string" },
        "rssi": { "type": "integer" }
      },
      "required": ["type", "address"]
    },
    "scan_done": {
      "type": "object",
      "properties": { "type": { "const": "scan_done" } },
      "required": ["type"]
    },
    "pair_request": {
      "type": "object",
      "properties": {
        "type": { "const": "pair_request" },
        "kind": { "enum": ["confirm", "passkey_display", "passkey_entry", "pin"] },
        "address": { "$ref": "#/$defs/address" },
        "code": { "type": "string", "pattern": "^[0-9]{6}$" },
        "timeout_ms": { "type": "integer", "minimum": 0 }
      },
      "required": ["type", "kind", "address", "timeout_ms"]
    },
    "error": {
      "type": "object",
      "properties": {
        "type": { "const": "error" },
        "code": {
          "enum": [
            "invalid_message", "invalid_state", "frame_too_large",
            "scan_failed", "connect_failed", "spp_not_found",
            "pairing_failed", "pairing_rejected", "pairing_timeout",
            "not_connected", "buffer_overflow", "internal"
          ]
        },
        "message": { "type": "string" },
        "request": { "type": "string" }
      },
      "required": ["type", "code", "message"]
    }
  }
}
```

| `kind` | O que o frontend faz |
|---|---|
| `confirm` | Mostra `code` e pede para aceitar ou recusar |
| `passkey_display` | Mostra `code` para ser digitado no dispositivo; só envia `pair_reply` para cancelar |
| `passkey_entry` | Pede o número exibido pelo dispositivo |
| `pin` | Pede o PIN do dispositivo |

O `code` de `error` é o que o frontend usa na lógica; `message` é apenas texto para diagnóstico.

## Exemplo

```text
← {"type":"state","version":1,"state":"idle"}
→ {"type":"scan"}
← {"type":"state","version":1,"state":"scanning"}
← {"type":"scan_result","address":"AA:BB:CC:DD:EE:FF","name":"HC-05","rssi":-52}
← {"type":"scan_done"}
← {"type":"state","version":1,"state":"idle"}
→ {"type":"connect","address":"AA:BB:CC:DD:EE:FF"}
← {"type":"state","version":1,"state":"connecting","device":{"address":"AA:BB:CC:DD:EE:FF","name":"HC-05"}}
← {"type":"pair_request","kind":"pin","address":"AA:BB:CC:DD:EE:FF","timeout_ms":60000}
→ {"type":"pair_reply","accept":true,"pin":"1234"}
← {"type":"state","version":1,"state":"connected","device":{"address":"AA:BB:CC:DD:EE:FF","name":"HC-05"}}
⇄ quadros binários
```

## Ciclo de vida do WebSocket

- Ao aceitar um cliente, o ESP32 envia `state`. Se houver um pareamento pendente, reenvia `pair_request` com o tempo restante.
- Quando um cliente novo chega, o anterior é encerrado com o código de fechamento `4000`. Quem recebe `4000` **não** reconecta sozinho, para que dois clientes não fiquem se derrubando.
- Em qualquer outro fechamento, o frontend reconecta automaticamente.
- A queda do WebSocket não afeta a conexão Bluetooth.

## Requisitos para o cliente

- O celular precisa estar na rede WiFi do ESP32 e confiar na CA local, disponível em `http://192.168.4.1/ca.crt`.
- A aplicação pode ser servida por HTTPS em um host público. Validado no iPhone e no Chrome do Windows; o Android ainda não foi testado.
- A rede do ESP32 não tem internet, então a aplicação precisa abrir sem ela.
- Envios maiores que 1024 bytes devem ser divididos em vários quadros binários.

## Consequências

- O protocolo é simples de depurar e não adiciona custo aos dados.
- Não há confirmação de entrega dos quadros binários; se precisar, fica a cargo do protocolo do dispositivo.
- Campos novos opcionais nos eventos não mudam a versão, e o frontend ignora os que não conhece. Remover ou mudar o significado de um campo, ou criar um comando obrigatório, exige nova versão e um novo ADR.
