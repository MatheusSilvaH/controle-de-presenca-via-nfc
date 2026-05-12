# Sistema de Validação de Matrícula via NFC

Sistema embarcado desenvolvido em Arduino que realiza a leitura de cartões NFC/RFID, consulta uma API REST para validar se a matrícula do aluno é cadastrada, e sinaliza o resultado visualmente por meio de LEDs indicadores.

---

## Como funciona

1. O aluno aproxima o cartão NFC do leitor PN532
2. O firmware lê o UID da tag e o converte em uma string de matrícula
3. O LED amarelo acende enquanto a requisição é processada
4. O Arduino realiza uma chamada `GET` HTTP para a API de validação
5. A API retorna um JSON com o resultado
6. Se `"valido": true` → LED verde acende por 3 segundos
7. Se `"valido": false` → LED vermelho acende por 3 segundos
8. O sistema aguarda o próximo cartão

Todos os eventos são registrados no Serial Monitor da Arduino IDE com detalhes do UID lido, matrícula enviada e resposta recebida.

---

## Hardware utilizado

### Arduino Uno
Microcontrolador principal. Responsável por orquestrar a leitura NFC, a comunicação com a API e o controle dos LEDs.

| Especificação | Valor |
|---|---|
| Microcontrolador | ATmega328P |
| Tensão de operação | 5V |
| Pinos digitais | 14 |
| Pinos analógicos | 6 |
| Flash | 32 KB |
| SRAM | 2 KB |

---

### Módulo NFC PN532 V3
Leitor/gravador NFC/RFID compatível com tags ISO 14443A (Mifare Classic, Mifare Ultralight, NTAG). Comunicação com o Arduino via protocolo I2C.

| Especificação | Valor |
|---|---|
| Tensão de operação | 3,3V – 5V |
| Protocolo usado | I2C |
| Endereço I2C | 0x24 |
| Frequência de operação | 13,56 MHz |
| Compatibilidade | ISO 14443A/B, Mifare, NTAG |

**Configuração dos switches DIP para I2C:**

| Switch | Posição |
|---|---|
| SW1 | OFF (para cima) |
| SW2 | ON (para baixo) |

**Conexões com o Arduino:**

| Pino PN532 | Pino Arduino |
|---|---|
| VCC | 5V |
| GND | GND |
| SDA | A4 |
| SCL | A5 |
| IRQ | D2 |
| RST | D3 |

---

### Ethernet Shield W5100
Shield de rede empilhado sobre o Arduino Uno. Permite conexão cabeada à rede local para realizar chamadas HTTP à API de validação. Utiliza os pinos SPI nativos do Arduino.

| Especificação | Valor |
|---|---|
| Chip de rede | WIZnet W5100 |
| Protocolo | TCP/IP com suporte a HTTP |
| Velocidade | 10/100 Mbps |
| Configuração de IP | DHCP (automático) |
| Interface | SPI (pinos 10, 11, 12, 13) |

> O pino **10 (CS)** é reservado pelo Ethernet Shield e não deve ser utilizado para outros fins.

---

### LEDs indicadores

Três LEDs com resistores de 220Ω em série, conectados aos pinos digitais do Arduino.

| LED | Pino | Significado |
|---|---|---|
| Verde | D6 | Matrícula válida |
| Amarelo | D7 | Aguardando resposta da API |
| Vermelho | D8 | Matrícula inválida ou erro |

---

## Diagrama de pinos (resumo)

```
Arduino Uno
│
├── D2  ────────── IRQ (PN532)
├── D3  ────────── RST (PN532)
├── D6  ────────── LED Verde (+)
├── D7  ────────── LED Amarelo (+)
├── D8  ────────── LED Vermelho (+)
├── D10 ────────── CS (Ethernet Shield — reservado)
├── D11 ────────── MOSI (Ethernet Shield)
├── D12 ────────── MISO (Ethernet Shield)
├── D13 ────────── SCK (Ethernet Shield)
├── A4  ────────── SDA (PN532)
├── A5  ────────── SCL (PN532)
├── 5V  ────────── VCC (PN532)
└── GND ────────── GND (PN532 + catodos dos LEDs)
```

---

## Dependências de software

Instalar todas pelo **Library Manager** da Arduino IDE (`Sketch > Include Library > Manage Libraries`):

| Biblioteca | Autor | Versão |
|---|---|---|
| Adafruit PN532 | Adafruit | qualquer |
| Ethernet | Arduino | built-in |
| ArduinoJson | Benoit Blanchon | 6.x |

---

## Configuração do firmware

Antes de gravar, edite as constantes no início do arquivo `firmware_nfc_validacao.ino`:

```cpp
// IP do servidor onde a API está rodando
IPAddress serverIP(192, 168, 1, 100);

// Porta HTTP da API
const int serverPort = 8080;

// Caminho do endpoint
const char apiPath[] = "/api/validar";
```

---

## API esperada

O firmware realiza uma requisição HTTP GET no seguinte formato:

```
GET /api/validar?matricula=A3F2C1D0 HTTP/1.1
Host: 192.168.1.100
Connection: close
```

A API deve retornar um JSON com a chave `valido` (ou `valid`):

```json
{ "valido": true }
```

```json
{ "valido": false }
```

---

## Serial Monitor

Abrir em **9600 baud**. A cada leitura de cartão o firmware exibe:

```
----------------------------------------
[NFC] Tag detectada!
  Comprimento do UID : 4 bytes
  UID (hex bruto)    : A3 F2 C1 D0
  Matricula enviada  : A3F2C1D0
----------------------------------------
[API] Conectando a 192.168.1.100:8080
[API] GET /api/validar?matricula=A3F2C1D0
[API] Body: {"valido": true}
[API] Matricula VALIDA → LED Verde

Aguardando proximo cartao...
```

---

## Indicadores de erro na inicialização

Se houver falha durante o `setup()`, o sistema entra em loop de pisca antes de aceitar leituras:

| Situação | LED |
|---|---|
| PN532 não encontrado | Vermelho pisca continuamente |
| Falha no DHCP / rede | Amarelo pisca continuamente |

Nesses casos verificar fiação, switches DIP do PN532 e cabo de rede.

---

## Estrutura do projeto

```
firmware_nfc_validacao/
├── firmware_nfc_validacao.ino   — firmware principal
├── i2c_scanner.ino              — utilitário de diagnóstico I2C
└── README.md                    — este arquivo
```
