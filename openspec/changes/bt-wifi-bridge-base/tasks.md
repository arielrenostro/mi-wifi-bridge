## 1. Base do projeto

- [x] 1.1 Criar `firmware/` (PlatformIO, `framework = espidf`, `esp32dev`) com `.gitignore` e partição de aplicação única
- [x] 1.2 Criar `tools/` com o script que gera a CA local e o certificado do servidor (SAN `192.168.4.1`), com as chaves fora do Git

## 2. Prova do acesso seguro (antes do restante)

- [x] 2.1 Subir o AP WiFi com SSID e senha configuráveis
- [x] 2.2 Servir `/ca.crt` por HTTP e um WebSocket de eco em `wss://192.168.4.1/ws`
- [ ] 2.3 Publicar uma página de teste em HTTPS e validar em iPhone e Android; se o navegador bloquear, rever o design

## 3. Bluetooth

- [x] 3.1 Inicializar o Bluedroid em modo Clássico e implementar a busca
- [x] 3.2 Implementar a conexão SPP e a máquina de estados
- [ ] 3.3 Implementar o pareamento (confirmação, passkey, PIN) com limite de 60 s
- [x] 3.4 Implementar a persistência na NVS e a reconexão automática

## 4. Ponte

- [x] 4.1 Implementar o protocolo de controle e o cliente único conforme `docs/adr/0001-protocolo-websocket.md`
- [x] 4.2 Repassar os dados nos dois sentidos com filas e controle de congestionamento

## 5. Validação e documentação

- [ ] 5.1 Testar com um dispositivo SPP real os cenários das specs, medindo o heap livre
- [ ] 5.2 Atualizar o `README.md` e o ADR 0001, e documentar em `docs/` a geração dos certificados, a instalação da CA e a gravação do firmware
