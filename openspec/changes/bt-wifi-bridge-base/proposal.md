## Why

É preciso usar pelo celular (iPhone ou Android) um dispositivo que só fala Bluetooth Serial. O ESP32 faz a ponte: conecta no dispositivo por Bluetooth Clássico e oferece a comunicação, por WiFi, a uma aplicação cliente desenvolvida em outro projeto. Este repositório é só o firmware. Esta mudança cria a estrutura base do projeto: estabelecer a conexão e trocar dados.

## What Changes

- Firmware ESP-IDF (PlatformIO) para o ESP32-D0WD-V3 com 4 MB de flash.
- O ESP32 cria uma rede WiFi própria e oferece um WebSocket seguro (`wss://`).
- Certificados autoassinados: uma CA local, instalada no celular, assina o certificado do ESP32.
- Busca de dispositivos Bluetooth, conexão ao escolhido e pareamento com PIN ou confirmação de código pelo cliente.
- Dados repassados nos dois sentidos, sem interpretação.
- Reconexão automática, estado da conexão e erros informados ao cliente.
- Uma página de teste, só para desenvolvimento, para exercitar o protocolo.

Fora do escopo: o frontend definitivo (reaproveitado de outro projeto), BLE, atualização por OTA, interpretação do protocolo do dispositivo, mais de um dispositivo ou cliente ao mesmo tempo.

## Capabilities

### New Capabilities
- `wifi-secure-access`: rede WiFi do ESP32 e acesso `wss://` com certificado autoassinado.
- `bt-device-connection`: busca, conexão, pareamento, reconexão e estado do dispositivo Bluetooth.
- `ws-bridge`: protocolo do WebSocket e repasse de dados.

### Modified Capabilities

Nenhuma.

## Impact

- Repositório vazio: nascem `firmware/`, `frontend/` (só a página de teste), `tools/` e `docs/`.
- Cada celular precisa instalar e confiar na CA local.
- O projeto do cliente segue o ADR 0001 e precisa de uma hospedagem com HTTPS.
