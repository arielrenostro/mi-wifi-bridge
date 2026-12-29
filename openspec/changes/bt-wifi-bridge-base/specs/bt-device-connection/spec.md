## ADDED Requirements

### Requirement: Busca de dispositivos
O sistema SHALL buscar dispositivos Bluetooth Clássico visíveis e informar endereço, nome (quando houver) e intensidade do sinal de cada um. A busca SHALL ser permitida apenas sem dispositivo conectado.

#### Scenario: Busca concluída
- **WHEN** o cliente pede a busca no estado `idle`
- **THEN** o ESP32 envia um `scan_result` por dispositivo e termina com `scan_done`

#### Scenario: Busca durante conexão
- **WHEN** o cliente pede a busca com um dispositivo conectado
- **THEN** o ESP32 responde com um erro e mantém a conexão

### Requirement: Conexão ao dispositivo escolhido
O sistema SHALL conectar por SPP ao dispositivo escolhido e informar cada mudança de estado.

#### Scenario: Conexão com sucesso
- **WHEN** o cliente envia `connect` com o endereço de um dispositivo SPP ao alcance
- **THEN** o estado passa por `connecting` e chega a `connected`

#### Scenario: Falha na conexão
- **WHEN** o dispositivo não responde ou não oferece SPP
- **THEN** o ESP32 envia um `error` com o motivo e volta ao estado `idle`

### Requirement: Pareamento
O sistema SHALL repassar ao cliente os pedidos de PIN, passkey ou confirmação de código e aplicar a resposta do usuário.

#### Scenario: Dispositivo pede PIN
- **WHEN** o dispositivo exige um PIN
- **THEN** o ESP32 envia `pair_request` e usa o PIN recebido em `pair_reply`

#### Scenario: PIN errado, recusa ou sem resposta
- **WHEN** o PIN está errado, o usuário recusa ou não responde em 60 segundos
- **THEN** o pareamento é cancelado e o cliente recebe um `error`

### Requirement: Reconexão automática
O sistema SHALL guardar o último dispositivo conectado e reconectar após queda ou reinício, até o usuário desconectar ou esquecer o dispositivo.

#### Scenario: Queda da conexão
- **WHEN** a conexão Bluetooth cai
- **THEN** o estado passa a `reconnecting` e o ESP32 tenta de novo com espera crescente de até 30 segundos

#### Scenario: Desconexão pedida pelo usuário
- **WHEN** o cliente envia `disconnect`
- **THEN** o ESP32 encerra a conexão e não tenta reconectar
