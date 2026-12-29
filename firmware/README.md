# Firmware

Projeto PlatformIO (ESP-IDF) para o ESP32: rede WiFi, `http://192.168.4.1/ca.crt`, WebSocket `wss://192.168.4.1/ws` (protocolo no [ADR 0001](../docs/adr/0001-protocolo-websocket.md)) e Bluetooth Clássico (SPP). A [página de controle](../frontend/prototipo/index.html) serve para testar.

## Compilar e gravar

1. Copie `src/config.example.h` para `src/config.h` e defina a senha do WiFi.
2. Gere os certificados, a partir da raiz do repositório:

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\gen-certs.ps1
   ```

3. Grave, ajustando a porta:

   ```powershell
   & "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -d firmware -t upload --upload-port COM16
   ```
