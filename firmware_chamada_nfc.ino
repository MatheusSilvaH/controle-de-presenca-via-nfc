/*
 * ============================================================
 *  SISTEMA DE VALIDACAO DE PRESENCA VIA NFC (HCE / APDU)
 * ============================================================
 *  Hardware:
 *    - Arduino Uno
 *    - Modulo NFC PN532 V3 (via I2C)
 *    - Ethernet Shield W5100
 *    - LED Verde   -> pino 6
 *    - LED Amarelo -> pino 7
 *    - LED Vermelho -> pino 8
 *
 *  IMPORTANTE - le o CELULAR (HCE), nao a tag fisica:
 *    O celular (app) emite o UID do usuario salvo no banco, via Host
 *    Card Emulation. O leitor NAO usa o UID fisico do anti-colisao;
 *    ele troca comandos APDU com o celular:
 *      1. Detecta o celular como alvo ISO14443A
 *      2. Envia SELECT AID (F0 01 02 03 04 05 06)
 *      3. O app responde com [bytes ASCII do UID][90 00]
 *      4. O firmware extrai a string do UID (ex.: "CB13C8EEDE2C7082")
 *      5. Envia esse UID para a API validar
 *
 *  AVISO: o suporte do PN532 a APDU com celulares (HCE) e instavel;
 *  pode falhar de forma intermitente conforme o aparelho e a posicao.
 *
 *  Fluxo:
 *    1. Aguarda aproximacao do celular
 *    2. Recupera o UID do usuario via APDU (SELECT AID)
 *    3. Acende LED amarelo enquanto consulta a API
 *    4. POST /api/salas/registrar-leitura/  body: {"uid":"...","codigo_leitor":"Sala-01"}
 *    5. Resposta JSON {"resultado": true/false}
 *       -> true  = LED verde   (3 s)
 *       -> false = LED vermelho (3 s)
 *
 *  Bibliotecas (instalar via Library Manager):
 *    - Adafruit PN532  (by Adafruit)
 *    - Ethernet        (built-in / Arduino)
 *    - ArduinoJson     (by Benoit Blanchon) v6.x
 * ============================================================
 */

#include <Wire.h>
#include <Adafruit_PN532.h>
#include <SPI.h>
#include <Ethernet.h>
#include <ArduinoJson.h>

// ─── Pinos dos LEDs ─────────────────────────────────────────
#define LED_VERDE    6
#define LED_AMARELO  7
#define LED_VERMELHO 8

// ─── PN532 via I2C ──────────────────────────────────────────
// SDA -> A4  |  SCL -> A5
// IRQ -> D2  |  RST -> D3
#define PN532_IRQ  2
#define PN532_RST  3
Adafruit_PN532 nfc(PN532_IRQ, PN532_RST);

// ─── Ethernet Shield W5100 ──────────────────────────────────
// Usa pinos SPI: 10 (CS), 11, 12, 13
byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };

// ─── Configuracao da API ────────────────────────────────────
IPAddress serverIP(192, 168, 100, 63); // IP do servidor
const int  serverPort = 8000;          // Porta HTTP
const char apiPath[]  = "/api/salas/registrar-leitura/";  // Endpoint POST (com barra final)

// Identificador fixo deste leitor
const char CODIGO_LEITOR[] = "Sala-01";

// ─── AID do app (deve ser igual ao registrado no apduservice.xml) ───
// SELECT APDU: 00 A4 04 00 <len> <AID...> 00
const uint8_t SELECT_APDU[] = {
  0x00, 0xA4, 0x04, 0x00,            // CLA INS P1 P2
  0x07,                             // Lc = 7 bytes de AID
  0xF0, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06,  // AID
  0x00                             // Le
};

// Tempo (ms) que o LED de resultado fica aceso
const unsigned long LED_RESULT_TIME = 3000;

// ─── Prototipos ──────────────────────────────────────────────
void  acenderLed(int pino);
void  apagarTodosLeds();
bool  consultarAPI(const String& uid);
bool  lerUidDoCelular(String& uidOut);
bool  ativarAlvo();

// ============================================================
void setup() {
  Serial.begin(9600);
  Serial.println(F("\n=== Sistema de Validacao de Matricula ==="));

  pinMode(LED_VERDE,    OUTPUT);
  pinMode(LED_AMARELO,  OUTPUT);
  pinMode(LED_VERMELHO, OUTPUT);
  apagarTodosLeds();

  // Inicializa NFC
  nfc.begin();
  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    Serial.println(F("[ERRO] Modulo PN532 nao encontrado!"));
    while (1) {
      digitalWrite(LED_VERMELHO, HIGH); delay(300);
      digitalWrite(LED_VERMELHO, LOW);  delay(300);
    }
  }
  Serial.print(F("[NFC] PN532 encontrado. Firmware: "));
  Serial.println((versiondata >> 16) & 0xFF, DEC);
  nfc.SAMConfig();

  // Inicializa Ethernet via DHCP
  Serial.println(F("[ETH] Obtendo IP via DHCP..."));
  if (Ethernet.begin(mac) == 0) {
    Serial.println(F("[ERRO] Falha no DHCP! Verifique o cabo/rede."));
    while (1) {
      digitalWrite(LED_AMARELO, HIGH); delay(200);
      digitalWrite(LED_AMARELO, LOW);  delay(200);
    }
  }
  Serial.print(F("[ETH] IP obtido: "));
  Serial.println(Ethernet.localIP());
  Serial.println(F("\nAguardando aproximacao de cartao NFC...\n"));
}

// ============================================================
void loop() {
  // 1) Ativa o celular como alvo ISO14443A usando inListPassiveTarget.
  //    Diferente de readPassiveTargetID, esta sequencia deixa o canal
  //    pronto para troca de APDU (ISO-DEP / cartao tipo-4) com HCE.
  if (!ativarAlvo()) {
    return; // nenhum alvo no campo; segue aguardando
  }

  Serial.println(F("----------------------------------------"));
  Serial.println(F("[NFC] Alvo detectado. Recuperando UID via APDU..."));

  // 2) Pede ao app (via SELECT AID) o UID do usuario salvo no banco.
  String uidStr;
  if (!lerUidDoCelular(uidStr)) {
    Serial.println(F("[NFC] Nao foi possivel obter o UID do celular."));
    Serial.println(F("      Verifique: app na Home com presenca habilitada,"));
    Serial.println(F("      AID igual nos dois lados, e aproxime devagar."));
    acenderLed(LED_VERMELHO);
    delay(LED_RESULT_TIME);
    apagarTodosLeds();
    delay(500);
    return;
  }

  Serial.print(F("  UID do usuario     : "));
  Serial.println(uidStr);
  Serial.print(F("  Codigo do leitor   : "));
  Serial.println(CODIGO_LEITOR);
  Serial.println(F("----------------------------------------"));

  acenderLed(LED_AMARELO);

  bool valido = consultarAPI(uidStr);

  apagarTodosLeds();

  if (valido) {
    Serial.println(F("[API] VALIDO -> LED Verde"));
    acenderLed(LED_VERDE);
  } else {
    Serial.println(F("[API] INVALIDO -> LED Vermelho"));
    acenderLed(LED_VERMELHO);
  }

  delay(LED_RESULT_TIME);
  apagarTodosLeds();
  delay(500);
  Serial.println(F("\nAguardando proximo celular..."));
}

// ============================================================
// Ativa um alvo ISO14443A (celular) usando o metodo publico
// inListPassiveTarget() da Adafruit. Ele deixa o PN532 no estado
// correto para a troca de APDU (inDataExchange) com HCE.
// Retorna true se um alvo foi ativado.
// ============================================================
bool ativarAlvo() {
  // inListPassiveTarget() sem argumentos: ativa 1 alvo 106kbps tipo A
  // e retorna true se encontrou. Metodo publico da biblioteca.
  return nfc.inListPassiveTarget();
}

// ============================================================
// Recupera o UID do usuario diretamente do celular (HCE) trocando
// um comando SELECT AID por APDU. O app responde com:
//     [bytes ASCII do UID][0x90 0x00]
// Retorna true e preenche uidOut se obtiver o UID; false caso contrario.
// ============================================================
bool lerUidDoCelular(String& uidOut) {
  uint8_t resposta[64];
  uint8_t respLen = sizeof(resposta);

  Serial.println(F("[APDU] Enviando SELECT AID..."));

  // Envia o SELECT AID e recebe a resposta APDU do app.
  bool ok = nfc.inDataExchange(
    (uint8_t*)SELECT_APDU, sizeof(SELECT_APDU),
    resposta, &respLen
  );

  if (!ok) {
    Serial.println(F("[APDU] inDataExchange falhou (sem resposta do app)."));
    return false;
  }

  Serial.print(F("[APDU] Resposta recebida ("));
  Serial.print(respLen);
  Serial.println(F(" bytes):"));
  Serial.print(F("       "));
  for (uint8_t i = 0; i < respLen; i++) {
    if (resposta[i] < 0x10) Serial.print(F("0"));
    Serial.print(resposta[i], HEX);
    Serial.print(F(" "));
  }
  Serial.println();

  // Precisa de pelo menos o status word (2 bytes: 90 00).
  if (respLen < 2) {
    Serial.println(F("[APDU] Resposta curta demais."));
    return false;
  }

  // Os 2 ultimos bytes sao o status word; deve ser 0x90 0x00 (sucesso).
  uint8_t sw1 = resposta[respLen - 2];
  uint8_t sw2 = resposta[respLen - 1];
  if (sw1 != 0x90 || sw2 != 0x00) {
    Serial.print(F("[APDU] Status word inesperado: "));
    if (sw1 < 0x10) Serial.print(F("0")); Serial.print(sw1, HEX);
    Serial.print(F(" "));
    if (sw2 < 0x10) Serial.print(F("0")); Serial.println(sw2, HEX);
    return false;
  }

  // Os bytes antes do status word sao o UID em ASCII.
  uint8_t uidBytes = respLen - 2;
  if (uidBytes == 0) {
    Serial.println(F("[APDU] Resposta sem UID."));
    return false;
  }

  String result = "";
  for (uint8_t i = 0; i < uidBytes; i++) {
    result += (char)resposta[i];
  }
  uidOut = result;
  return true;
}

// ============================================================
// Envia POST HTTP com JSON:
// {"uid":"A3F2C1D0","codigo_leitor":"Sala-01"}
// Aguarda resposta {"valido": true} ou {"valido": false}
// ============================================================
bool consultarAPI(const String& uid) {
  EthernetClient client;

  Serial.print(F("[API] Conectando a "));
  Serial.print(serverIP);
  Serial.print(F(":"));
  Serial.println(serverPort);

  if (!client.connect(serverIP, serverPort)) {
    Serial.println(F("[ERRO] Falha ao conectar na API!"));
    return false;
  }

  // Monta o body JSON com aspas retas simples
  String body = "{";
  body += "\"uid\":\"";
  body += uid;
  body += "\",\"codigo_leitor\":\"";
  body += CODIGO_LEITOR;
  body += "\"}";

  Serial.print(F("[API] POST "));
  Serial.println(apiPath);
  Serial.print(F("[API] Body enviado: "));
  Serial.println(body);

  // Envia requisicao HTTP POST
  client.print(F("POST "));
  client.print(apiPath);
  client.println(F(" HTTP/1.1"));
  client.print(F("Host: "));
  client.println(serverIP);
  client.println(F("Content-Type: application/json"));
  client.print(F("Content-Length: "));
  client.println(body.length());
  client.println(F("Connection: close"));
  client.println();
  client.println(body);

  // Aguarda resposta (timeout 5 s)
  unsigned long timeout = millis();
  while (!client.available()) {
    if (millis() - timeout > 5000) {
      Serial.println(F("[ERRO] Timeout na resposta da API!"));
      client.stop();
      return false;
    }
  }

  // Descarta cabecalhos HTTP ate a linha em branco
  bool cabecalhoFinalizado = false;
  String linha = "";
  while (client.available()) {
    char c = client.read();
    if (c == '\n') {
      if (linha.length() == 0 || linha == "\r") {
        cabecalhoFinalizado = true;
        break;
      }
      linha = "";
    } else if (c != '\r') {
      linha += c;
    }
  }

  if (!cabecalhoFinalizado) {
    Serial.println(F("[ERRO] Resposta HTTP malformada!"));
    client.stop();
    return false;
  }

  // Le o body da resposta
  String resposta = "";
  while (client.available()) {
    resposta += (char)client.read();
  }
  client.stop();

  Serial.print(F("[API] Resposta: "));
  Serial.println(resposta);

  // Parse JSON da resposta
  StaticJsonDocument<128> doc;
  DeserializationError erro = deserializeJson(doc, resposta);
  if (erro) {
    Serial.print(F("[ERRO] JSON invalido: "));
    Serial.println(erro.c_str());
    return false;
  }

  // A API responde com a chave "resultado": {"resultado": true/false}
  if (doc.containsKey("resultado")) {
    return doc["resultado"].as<bool>();
  }

  Serial.println(F("[AVISO] Chave 'resultado' nao encontrada no JSON."));
  return false;
}

// ============================================================
// Utilitarios de LED
// ============================================================
void acenderLed(int pino) {
  apagarTodosLeds();
  digitalWrite(pino, HIGH);
}

void apagarTodosLeds() {
  digitalWrite(LED_VERDE,    LOW);
  digitalWrite(LED_AMARELO,  LOW);
  digitalWrite(LED_VERMELHO, LOW);
}
