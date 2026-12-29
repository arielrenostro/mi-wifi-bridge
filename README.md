# mi-wifi-bridge

Ponte entre um dispositivo Bluetooth Serial (SPP) e um celular, feita com um ESP32. Este repositório contém o **firmware**; o frontend definitivo é desenvolvido em outro projeto, que segue o [protocolo](docs/adr/0001-protocolo-websocket.md). O ESP32 conecta no dispositivo por Bluetooth Clássico, cria uma rede WiFi e repassa os dados à aplicação cliente por WebSocket seguro.

```
Dispositivo  <-- Bluetooth SPP -->  ESP32  <-- WiFi (wss) -->  aplicação no celular
```

**Situação:** busca, conexão, reconexão e repasse de dados funcionando. O que falta está em [openspec/changes/bt-wifi-bridge-base](openspec/changes/bt-wifi-bridge-base/).

## Estrutura

| Pasta | Conteúdo |
|---|---|
| [docs/](docs/) | Documentação e decisões de arquitetura (ADR) |
| [firmware/](firmware/) | Projeto PlatformIO (ESP-IDF) do ESP32 |
| [frontend/](frontend/) | Página de teste para desenvolvimento |
| [tools/](tools/) | Ferramentas gerais |
| [openspec/](openspec/) | Especificações e mudanças |

## Hardware

ESP32 original (testado com o ESP32-D0WD-V3, 4 MB de flash). S2, S3, C3 e C6 não têm Bluetooth Clássico.

## Compilar e gravar

Veja o passo a passo em [firmware/README.md](firmware/README.md#compilar-e-gravar).

## Documentação

- [ADR 0001: Protocolo WebSocket](docs/adr/0001-protocolo-websocket.md)
