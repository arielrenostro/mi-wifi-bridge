## ADDED Requirements

### Requirement: Rede WiFi própria
O ESP32 SHALL criar uma rede WiFi WPA2, com nome e senha configuráveis, e responder no IP `192.168.4.1`.

#### Scenario: Celular entra na rede
- **WHEN** o celular conecta com a senha correta
- **THEN** ele alcança o ESP32 em `192.168.4.1`

### Requirement: WebSocket seguro
O ESP32 SHALL oferecer o WebSocket em `wss://192.168.4.1/ws` com um certificado assinado pela CA local do projeto.

#### Scenario: CA instalada
- **WHEN** o celular confia na CA local e o cliente abre o WebSocket
- **THEN** a conexão é estabelecida sem erro de certificado

#### Scenario: CA não instalada
- **WHEN** o celular não confia na CA local
- **THEN** a conexão falha na validação do certificado

### Requirement: Distribuição da CA
O ESP32 SHALL entregar o certificado público da CA em `http://192.168.4.1/ca.crt`. Nenhuma chave privada SHALL ser exposta pela rede ou versionada no Git.

#### Scenario: Download da CA
- **WHEN** o celular acessa `http://192.168.4.1/ca.crt`
- **THEN** recebe o certificado público da CA
