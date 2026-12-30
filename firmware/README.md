# Firmware

Projeto PlatformIO (ESP-IDF) para o ESP32: rede WiFi, `http://192.168.4.1/ca.crt`, WebSocket `wss://192.168.4.1/ws` (protocolo no [ADR 0001](../docs/adr/0001-protocolo-websocket.md)) e Bluetooth Clássico (SPP). A [página de controle](../frontend/prototipo/index.html) serve para testar.

## Compilar e gravar

Siga a seção do seu sistema: [Windows](#windows) ou [Linux](#linux). Os comandos rodam a partir da raiz do repositório.

A CA fica em `tools/ca/` e os arquivos do ESP32 em `firmware/certs/`, ambos fora do Git. Guarde `tools/ca/`: com uma CA nova, o celular precisa instalar o certificado outra vez. Para usar a mesma CA em outro computador, copie essa pasta antes de gerar os certificados. O certificado do servidor vale 825 dias; para renovar, gere de novo e grave o firmware.

## Windows

Comandos para PowerShell.

### Pré-requisitos

- [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html) ou a extensão PlatformIO IDE do VS Code. O ESP-IDF e o compilador são baixados na primeira compilação, que precisa de internet e demora mais.
- [Git para Windows](https://git-scm.com/download/win), que traz o `openssl` usado nos certificados.
- ESP32 original ligado por um cabo USB de dados. Se nenhuma porta aparecer, instale o driver do conversor USB-serial da placa (em geral CP210x ou CH340).

O `pio` normalmente não fica no `PATH`. Crie um atalho, válido para o terminal aberto:

```powershell
Set-Alias pio "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe"
```

### 1. Configurar o WiFi (só na primeira vez)

```powershell
Copy-Item firmware\src\config.example.h firmware\src\config.h
```

Edite `firmware\src\config.h` e defina `WIFI_AP_PASSWORD`, com 8 a 63 caracteres. Sem isso a compilação falha.

### 2. Gerar os certificados (só na primeira vez)

```powershell
powershell -ExecutionPolicy Bypass -File tools\gen-certs.ps1
```

### 3. Compilar

```powershell
pio run -d firmware
```

Termina com `SUCCESS`. Este passo não precisa da placa.

### 4. Gravar no ESP32

Descubra a porta:

```powershell
pio device list
```

Grave, trocando `COM16` pela porta da sua placa:

```powershell
pio run -d firmware -t upload --upload-port COM16
```

O comando recompila o que mudou antes de gravar.

### 5. Acompanhar o log serial

```powershell
pio device monitor -d firmware --port COM16
```

A velocidade (115200) vem do `platformio.ini`. Saia com `Ctrl+C`.

## Linux

Comandos para Bash.

### Pré-requisitos

- [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html). O `tools/build.sh` o encontra no `PATH` ou em `~/.platformio/penv/bin`. O ESP-IDF e o compilador são baixados na primeira compilação, que precisa de internet e demora mais.
- `git`, `openssl` (1.1.1 ou mais novo) e o módulo `venv` do Python. No Ubuntu e no Debian:

  ```bash
  sudo apt install git openssl python3-venv
  ```

- ESP32 original ligado por um cabo USB de dados.
- Permissão para usar a porta serial. Rode o comando abaixo e entre de novo na sessão (no Arch o grupo é `uucp`):

  ```bash
  sudo usermod -aG dialout "$USER"
  ```

### 1. Configurar o WiFi (só na primeira vez)

```bash
cp firmware/src/config.example.h firmware/src/config.h
```

Edite `firmware/src/config.h` e defina `WIFI_AP_PASSWORD`, com 8 a 63 caracteres. Sem isso a compilação falha.

### 2. Gerar os certificados (só na primeira vez)

```bash
tools/gen-certs.sh
```

### 3. Compilar

```bash
tools/build.sh
```

Termina com `SUCCESS`. Este passo não precisa da placa.

### 4. Gravar no ESP32

```bash
tools/build.sh upload /dev/ttyUSB0
```

A porta costuma ser `/dev/ttyUSB0` ou `/dev/ttyACM0`; liste com `ls /dev/ttyUSB* /dev/ttyACM*`. Sem informar a porta, o PlatformIO tenta detectá-la. O comando recompila o que mudou antes de gravar.

### 5. Acompanhar o log serial

```bash
tools/build.sh monitor /dev/ttyUSB0
```

A velocidade (115200) vem do `platformio.ini`. Saia com `Ctrl+C`.

## Instalar o certificado no iPhone

Faça uma vez em cada aparelho, e de novo se a CA mudar.

1. Conecte o iPhone à rede WiFi do ESP32.
2. No Safari, abra `http://192.168.4.1/ca.crt` (com `http`) e permita o download do perfil.
3. Em **Ajustes**, toque em **Perfil Baixado** (ou em **Geral > VPN e Gerenciamento de Dispositivo**) e instale o perfil.
4. Em **Ajustes > Geral > Sobre > Ajustes de Confiança de Certificado**, ligue a chave de **mi-wifi-bridge CA**. Sem este passo, o perfil fica instalado, mas o iPhone não confia na CA para HTTPS.
5. Abra `https://192.168.4.1` no Safari. A página deve mostrar `mi-wifi-bridge: certificado aceito.` sem nenhum aviso.

Se você já tinha aceitado o aviso de conexão não segura, apague antes os dados do site em **Ajustes > Safari > Avançado > Dados dos Sites**, para que a exceção não esconda o resultado do teste.

## Problemas comuns

| Sintoma | O que fazer |
|---|---|
| `Failed to connect to ESP32` ao gravar | Segure o botão `BOOT` da placa quando aparecer `Connecting...` e solte quando a gravação começar. |
| Porta ocupada ou acesso negado | Feche o monitor serial e outros programas que usem a porta. No Linux, confira o grupo `dialout`. |
| `Defina WIFI_AP_PASSWORD` | Revise a senha no `config.h` (passo 1). |
| Erro sobre `certs/ca.crt` ou `server.key` | Gere os certificados (passo 2). |
| Mudança no `sdkconfig.defaults` sem efeito | Apague `firmware/sdkconfig.esp32dev` e compile de novo. |
