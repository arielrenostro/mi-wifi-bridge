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

## Configurar a CA nos aparelhos

O certificado do ESP32 é assinado por uma CA local, que nenhum aparelho conhece. Sem instalá-la como confiável, o navegador mostra o aviso de conexão não segura. Faça isso uma vez em cada celular ou computador, e de novo se a CA mudar.

Em todos os sistemas:

1. Conecte o aparelho à rede WiFi do ESP32.
2. Baixe a CA em `http://192.168.4.1/ca.crt` (com `http`). O arquivo se chama `mi-wifi-bridge-ca.crt`.
3. Instale a CA como confiável, seguindo a subseção do seu sistema.
4. Feche e abra o navegador e acesse `https://192.168.4.1`. A página deve mostrar `mi-wifi-bridge: certificado aceito.` sem nenhum aviso.

Se você já tinha aceitado o aviso de conexão não segura, apague antes os dados do site no navegador, para que a exceção não esconda o resultado do teste.

Os nomes dos menus mudam conforme a versão do sistema.

### iPhone e iPad

1. Baixe a CA pelo Safari e permita o download do perfil.
2. Em **Ajustes**, toque em **Perfil Baixado** (ou em **Geral > VPN e Gerenciamento de Dispositivo**) e instale o perfil.
3. Em **Ajustes > Geral > Sobre > Ajustes de Confiança de Certificado**, ligue a chave de **mi-wifi-bridge CA**. Sem este passo, o perfil fica instalado, mas o sistema não confia na CA para HTTPS.

Para apagar uma exceção já aceita, use **Ajustes > Safari > Avançado > Dados dos Sites**.

### Android

1. Baixe a CA.
2. Em **Configurações**, procure por **Certificado CA**. O caminho costuma ser **Segurança > Criptografia e credenciais > Instalar um certificado > Certificado CA**.
3. Confirme o aviso e escolha o arquivo baixado.

O Android exige um bloqueio de tela para instalar certificados em algumas versões. O Firefox para Android não usa as CAs instaladas pelo usuário por padrão; use o Chrome.

### Windows

Na pasta do arquivo baixado, rode no PowerShell e confirme o aviso:

```powershell
certutil -user -addstore Root mi-wifi-bridge-ca.crt
```

Vale para o Chrome e o Edge, só para o seu usuário. No Firefox, se o aviso continuar, importe o arquivo em **Configurações > Privacidade e segurança > Certificados > Ver certificados > Autoridades**, marcando a confiança para sites.

### Linux

O Chrome e o Chromium usam o banco de certificados do usuário. Na pasta do arquivo baixado (no Ubuntu e no Debian, o `certutil` vem do pacote `libnss3-tools`):

```bash
mkdir -p ~/.pki/nssdb
certutil -d sql:$HOME/.pki/nssdb -A -t "C,," -n "mi-wifi-bridge CA" -i mi-wifi-bridge-ca.crt
```

No Firefox, importe o arquivo pelo mesmo caminho indicado em [Windows](#windows-1).

## Problemas comuns

| Sintoma | O que fazer |
|---|---|
| `Failed to connect to ESP32` ao gravar | Segure o botão `BOOT` da placa quando aparecer `Connecting...` e solte quando a gravação começar. |
| Porta ocupada ou acesso negado | Feche o monitor serial e outros programas que usem a porta. No Linux, confira o grupo `dialout`. |
| `Defina WIFI_AP_PASSWORD` | Revise a senha no `config.h` (passo 1). |
| Erro sobre `certs/ca.crt` ou `server.key` | Gere os certificados (passo 2). |
| Mudança no `sdkconfig.defaults` sem efeito | Apague `firmware/sdkconfig.esp32dev` e compile de novo. |
