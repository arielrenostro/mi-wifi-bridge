## ADDED Requirements

### Requirement: Repasse transparente
O sistema SHALL repassar os bytes entre o WebSocket e o dispositivo nos dois sentidos, em ordem e sem alteração, usando quadros binários.

#### Scenario: Celular para dispositivo
- **WHEN** o cliente envia um quadro binário com o dispositivo conectado
- **THEN** o dispositivo recebe os mesmos bytes

#### Scenario: Dispositivo para celular
- **WHEN** o dispositivo envia bytes
- **THEN** o cliente os recebe em quadros binários

#### Scenario: Sem dispositivo conectado
- **WHEN** o cliente envia dados sem dispositivo conectado
- **THEN** recebe um `error` e os dados são descartados

### Requirement: Mensagens de controle
Comandos, estados e erros SHALL trafegar como JSON em quadros de texto, separados dos dados.

#### Scenario: Cliente novo
- **WHEN** o cliente conecta ao WebSocket
- **THEN** recebe o `state` atual

#### Scenario: Mensagem inválida
- **WHEN** o ESP32 recebe um JSON inválido ou um `type` desconhecido
- **THEN** responde com um `error` e mantém o WebSocket aberto

### Requirement: Um cliente por vez
O sistema SHALL manter um único cliente WebSocket, substituindo o anterior quando um novo conecta.

#### Scenario: Segundo cliente
- **WHEN** um segundo cliente conecta
- **THEN** o primeiro é encerrado e a conexão Bluetooth continua

### Requirement: Protocolo documentado
As mensagens trocadas SHALL seguir os schemas do ADR `docs/adr/0001-protocolo-websocket.md`.

#### Scenario: Mensagem do firmware
- **WHEN** o ESP32 envia uma mensagem de controle
- **THEN** ela é válida segundo o schema de eventos
