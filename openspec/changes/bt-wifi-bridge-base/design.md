## Context

Repositório vazio. Placa verificada: ESP32-D0WD-V3 (rev. 3.1), 4 MB de flash, com Bluetooth Clássico. O dispositivo Bluetooth é escolhido em tempo de execução e precisa suportar SPP. O dispositivo que será usado conversa a 115200 baud: a ponte não configura essa taxa (o SPP só transporta bytes), mas ela dá a vazão a suportar na etapa 4, cerca de 11,5 KB/s em cada sentido.

## Goals / Non-Goals

**Goals:** ponte transparente e estável entre um dispositivo SPP e o cliente, com feedback de estado e de erros.

**Non-Goals:** frontend definitivo (fica em outro projeto), BLE, OTA, interpretar dados, múltiplos dispositivos ou clientes.

## Decisions

1. **ESP-IDF, não Arduino.** `esp_https_server` já traz WebSocket, e há controle sobre memória e convivência WiFi/BT. A alternativa Arduino exigiria bibliotecas de terceiros.
2. **Estrutura:** `firmware/` (projeto PlatformIO), `frontend/` (uma página de teste em HTML e JavaScript, só para desenvolvimento), `tools/` (ferramentas gerais, como a geração de certificados) e `docs/` (documentação e ADRs), com um `README.md` geral na raiz.
3. **Cliente hospedado, com `wss://`.** O cliente é uma aplicação web de outro projeto. Uma página HTTPS não pode abrir `ws://`. O ESP32 usa o IP fixo `192.168.4.1`.
4. **CA local + certificado de servidor**, em vez de um único certificado autoassinado: o celular confia na CA uma vez, e o certificado do ESP32 pode ser trocado depois. O certificado tem o IP no SAN, uso `serverAuth` e validade de até 825 dias (limite do iOS). A CA usa `nameConstraints` para valer apenas para `192.168.4.1`, o que limita o dano se a chave dela vazar. As chaves privadas ficam fora do Git. O ESP32 entrega o arquivo público da CA em `http://192.168.4.1/ca.crt`.
5. **Bluetooth:** Bluedroid só no modo Clássico (memória do BLE liberada), SPP como iniciador. Capacidade de E/S "display + teclado", para tratar confirmação de código, passkey e PIN legado. O SPP conecta com `ESP_SPP_SEC_NONE`: quando o ESP32 exige a autenticação, o ESP-IDF negocia "sem vínculo" e a chave não fica salva, então quem pede o pareamento é o outro lado. Um dispositivo que não peça conecta sem criptografia.
6. **Um WebSocket em `/ws`.** Texto leva JSON de controle; binário leva os dados. Mensagens, schemas, estados e ciclo de vida estão em `docs/adr/0001-protocolo-websocket.md`, a fonte única do protocolo.
7. **Reconexão:** o último dispositivo fica na NVS. Tentativas com espera de 1, 2, 4, 8, 16 e depois 30 s, sem limite, até `disconnect` ou `forget`. `disconnect` vale até o próximo `connect`, inclusive após reinício.
8. **Fluxo de dados:** filas de tamanho fixo nos dois sentidos, respeitando o aviso de congestionamento do SPP. Sem cliente conectado, os bytes recebidos são descartados.
9. **Partição:** uma única aplicação grande, sem OTA.

## Risks / Trade-offs

- **Chrome e acesso à rede local:** uma página pública que abre conexão com um IP privado pode exigir permissão ou ser bloqueada → testar primeiro, com um protótipo de `wss://` em iPhone e Android, antes do restante. Se falhar, o plano B é o ESP32 servir o front. Validado em 2026-12-29 com a página no GitHub Pages: funcionou no Chrome do Windows e no iPhone; falta o Android.
- **Rede sem internet:** o Android pode preferir os dados móveis e o iPhone pode sair da rede → documentar "manter conectado" ou desligar os dados móveis. O cliente precisa funcionar sem internet depois do primeiro acesso, o que cabe ao projeto dele.
- **RAM:** TLS, WiFi e Bluetooth Clássico juntos apertam a memória → um cliente só e medição do heap livre nos testes.
- **Rádio compartilhado:** a busca degrada o tráfego → busca permitida apenas sem dispositivo conectado.
- **Vazão com transmissão contínua (limitação conhecida):** o dispositivo real transmite sem parar. No teste de carga (`tools/teste_carga.py`) de 2026-12-29, 3 KB/s do dispositivo para o cliente passaram sem perdas, mas a 11,5 KB/s um envio WiFi ficou parado por cerca de 11 s e o WebSocket caiu; no sentido contrário passou cerca de 1 KB/s. Causa não confirmada; suspeita de disputa de rádio entre WiFi e Bluetooth (no teste, o PC também usava os dois) → decisão do usuário: avaliar com o dispositivo real e investigar se houver engasgos, atrasos ou quedas. O log `ws: falha no envio` mostra tempo parado e memória livre.
- **Chave do servidor dentro do firmware:** quem tiver a placa consegue extraí-la → aceitável para uso pessoal; a chave da CA nunca vai para a placa.
- **Acesso:** quem souber a senha do WiFi controla a ponte → WPA2 com senha definida na configuração, sem valor padrão no repositório.

## Open Questions

Nenhuma no firmware. A hospedagem do cliente é decisão do outro projeto.
