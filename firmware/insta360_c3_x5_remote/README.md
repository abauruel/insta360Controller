# Controle BLE para Insta360 X5 com ESP32-C3

Este firmware transforma um ESP32-C3 SuperMini em um controle BLE compatível com o perfil observado no controle YSG05A. A câmera conecta ao ESP32 e recebe comandos pela característica GATT `CE82`.

## Controles

Use um botão momentâneo normalmente aberto (NO):

- **Toque curto:** envia marcação (`MARCACAO`). O comando é enviado quando o botão é solto, desde que não tenha completado 3 segundos.
- **Pressionar por 3 segundos:** envia o comando de obturador (`GRAVAR`) uma única vez. A soltura não envia outro comando. O obturador é um toggle: alterna entre iniciar e parar gravação.

O comando só é enviado se a câmera estiver conectada e tiver assinado as notificações de `CE82`. O monitor serial informa o estado BLE e registra os quadros recebidos da câmera.

## Diagrama de ligação

No SuperMini típico, o botão usa GPIO0 e GND. O firmware ativa o pull-up interno, então não é necessário resistor externo.

```text
      ESP32-C3 SuperMini
      ┌──────────────────┐
      │                  │
GPIO0 ├───────o  o───────┤ GND
      │       botão      │
      │   momentâneo NO  │
      │                  │
GPIO8 ├── LED interno    │  (indicador da placa, ativo em LOW)
      └──────────────────┘
```

O botão deve fechar contato entre GPIO0 e GND somente enquanto pressionado. Faça as ligações com a placa desconectada do USB. Não aplique 5 V aos GPIOs. O LED GPIO8 é integrado na placa e não precisa de ligação externa. Há variações de SuperMini; confirme os rótulos GPIO na sua placa.

## Diagrama de operação do botão

```mermaid
flowchart TD
    A[Botão solto] --> B[Pressionado: inicia contagem]
    B --> C{Completou 3 segundos?}
    C -- Sim --> D[Envia GRAVAR uma vez]
    D --> E[Soltar: não envia outro comando]
    E --> A
    C -- Ainda não --> F{Botão foi solto?}
    F -- Sim --> G[Envia MARCACAO]
    G --> A
    F -- Não --> C
```

O firmware aplica debounce de 35 ms para reduzir acionamentos falsos. A contagem longa começa quando o pressionamento é reconhecido após o debounce.

## Comunicação BLE

```mermaid
sequenceDiagram
    participant C3 as ESP32-C3 (periférico BLE)
    participant X5 as Insta360 X5 (central BLE)
    C3->>X5: Anuncia "Insta360 GPS Remote C3" / serviço CE80
    X5->>C3: Conecta e assina notificações CE82
    Note over C3,X5: A câmera também envia quadros GATT pela característica CE81
    alt Toque curto
        C3->>X5: Notify CE82: FC EF FE 86 00 03 01 01 00
    else Pressionado por 3 segundos
        C3->>X5: Notify CE82: FC EF FE 86 00 03 01 02 00
    end
```

| Uso | Quadro enviado em `CE82` |
|---|---|
| Marcação | `FC EF FE 86 00 03 01 01 00` |
| Obturador (iniciar/parar gravação) | `FC EF FE 86 00 03 01 02 00` |

O firmware não inicia conexão com a câmera: ele anuncia o perfil e aguarda a câmera conectar. Se `CE82` não estiver assinado, os comandos são bloqueados e o monitor mostra um erro.

## LED e indicação de gravação

O LED interno em GPIO8 pisca quando `recordingEstimate` está ligado e fica apagado quando está desligado. Cada envio bem-sucedido do comando de obturador alterna essa estimativa.

**A estimativa ainda não é uma confirmação da câmera.** Os quadros recebidos em `CE81` são registrados em hexadecimal, mas ainda não foi identificado neles um campo confiável que informe se a gravação realmente começou ou parou. Além disso, a estimativa começa desligada após reiniciar o ESP32; se a câmera já estiver gravando, o LED poderá ficar fora de sincronia até o próximo comando.

## Monitor serial

- Velocidade: **115200 baud**, 8-N-1.
- Comandos digitados no monitor: `GRAVAR` ou `G`, `MARCACAO` ou `M`/`MARK`, `STATUS` e `AJUDA`.
- `STATUS` mostra conexão, assinatura de `CE82` e anúncio BLE.
- Linhas `[RX]` mostram UUID, tamanho e bytes dos dados enviados pela câmera.
- Linhas `[TX]` mostram o comando enviado e se a chamada de notificação foi aceita pela biblioteca BLE.

Para os botões físicos, o monitor pode ficar fechado; a câmera precisa permanecer conectada e com `CE82` assinado.

## Compilar e gravar

Abra esta pasta no PlatformIO e use o ambiente `esp32-c3-supermini`:

```powershell
platformio run -e esp32-c3-supermini
platformio run -e esp32-c3-supermini --target upload --upload-port COM5
```

O arquivo `platformio.ini` define `monitor_speed = 115200` e `upload_speed = 115200`.

## Arquivos e perfil

- Código principal: `src/main.cpp`.
- Nome anunciado: `Insta360 GPS Remote C3`.
- Serviço principal: `CE80`; escrita da câmera: `CE81`; notificações do ESP32: `CE82`; informação do remoto: `CE83`.
- Serviço secundário cadastrado no perfil GATT: `D0FF`.
- Dependência BLE: NimBLE-Arduino.

Este firmware é um projeto separado do firmware TTGO; não altera o código da TTGO.
