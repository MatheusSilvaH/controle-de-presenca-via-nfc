/*
 * ============================================================
 *  SISTEMA DE VALIDAÇÃO DE MATRÍCULA VIA NFC
 * ============================================================
 *  Hardware:
 *    - Arduino Uno
 *    - Módulo NFC PN532 (via I2C)
 *    - Ethernet Shield W5100
 *    - LED Verde  → pino 6
 *    - LED Amarelo → pino 7
 *    - LED Vermelho → pino 8
 *
 *  Fluxo:
 *    1. Aguarda aproximação de tag NFC
 *    2. Lê o UID e converte para string de matrícula
 *    3. Acende LED amarelo enquanto consulta a API
 *    4. GET /api/validar?matricula=XXXX
 *    5. Resposta JSON {"valido": true/false}
 *       → true  = LED verde  (3 s)
 *       → false = LED vermelho (3 s)
 *
 *  Bibliotecas necessárias (instalar via Library Manager):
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

// ─── Configuração dos pinos dos LEDs ───────────────────────
#define LED_VERDE    6
#define LED_AMARELO  7
#define LED_VERMELHO 8

// ─── PN532 via I2C ──────────────────────────────────────────
// SDA → A4, SCL → A5 (padrão I2C do Uno)
// IRQ e RST: pinos de sinalização do módulo PN532
// IRQ → D2, RST → D3  (ajuste se usar outros pinos)
#define PN532_IRQ   2
#define PN532_RST   3
Adafruit_PN532 nfc(PN532_IRQ, PN532_RST);

byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };

// ─── Configuração da API ────────────────────────────────────
IPAddress serverIP(192, 168, 1, 100);  // IP do servidor da API
const int  serverPort    = 8080;       // Porta HTTP
const char apiPath[]     = "/api/validar"; // Endpoint base

const unsigned long LED_RESULT_TIME = 3000;

void acenderLed(int pino);
void apagarTodosLeds();
bool consultarAPI(const String& matricula);
String uidParaMatricula(uint8_t* uid, uint8_t uidLen);

void setup() {
  Serial.begin(9600);
  Serial.println(F("\n=== Sistema de Validacao de Matricula ==="));

  pinMode(LED_VERDE,    OUTPUT);
  pinMode(LED_AMARELO,  OUTPUT);
  pinMode(LED_VERMELHO, OUTPUT);
  apagarTodosLeds();

  nfc.begin();
  uint32_t versiondata = nfc.getFirmwareVersion();
  if (!versiondata) {
    Serial.println(F("[ERRO] Modulo PN532 nao encontrado!"));
    while (1) {
      digitalWrite(LED_VERMELHO, HIGH);
      delay(300);
      digitalWrite(LED_VERMELHO, LOW);
      delay(300);
    }
  }
  Serial.print(F("[NFC] PN532 encontrado. Firmware: "));
  Serial.println((versiondata >> 16) & 0xFF, DEC);
  nfc.SAMConfig();

  Serial.println(F("[ETH] Obtendo IP via DHCP..."));
  if (Ethernet.begin(mac) == 0) {
    Serial.println(F("[ERRO] Falha no DHCP! Verifique o cabo/rede."));
    while (1) {
      digitalWrite(LED_AMARELO, HIGH);
      delay(200);
      digitalWrite(LED_AMARELO, LOW);
      delay(200);
    }
  }
  Serial.print(F("[ETH] IP obtido: "));
  Serial.println(Ethernet.localIP());

  Serial.println(F("\nAguardando aproximacao de cartao NFC...\n"));
}

void loop() {
  uint8_t uid[7];
  uint8_t uidLen = 0;

  bool detectado = nfc.readPassiveTargetID(
    PN532_MIFARE_ISO14443A, uid, &uidLen, 1000
  );

  if (!detectado) return;

  String matricula = uidParaMatricula(uid, uidLen);

  Serial.println(F("----------------------------------------"));
  Serial.println(F("[NFC] Tag detectada!"));
  Serial.print(F("  Comprimento do UID : "));
  Serial.print(uidLen);
  Serial.println(F(" bytes"));
  Serial.print(F("  UID (hex bruto)    : "));
  for (uint8_t i = 0; i < uidLen; i++) {
    if (uid[i] < 0x10) Serial.print(F("0"));
    Serial.print(uid[i], HEX);
    if (i < uidLen - 1) Serial.print(F(" "));
  }
  Serial.println();
  Serial.print(F("  Matricula enviada  : "));
  Serial.println(matricula);
  Serial.println(F("----------------------------------------"));

  acenderLed(LED_AMARELO);

  bool valido = consultarAPI(matricula);

  apagarTodosLeds();

  if (valido) {
    Serial.println(F("[API] Matricula VALIDA → LED Verde"));
    acenderLed(LED_VERDE);
  } else {
    Serial.println(F("[API] Matricula INVALIDA → LED Vermelho"));
    acenderLed(LED_VERMELHO);
  }

  delay(LED_RESULT_TIME);
  apagarTodosLeds();

  delay(500);
  Serial.println(F("\nAguardando proximo cartao..."));
}

String uidParaMatricula(uint8_t* uid, uint8_t uidLen) {
  String result = "";
  for (uint8_t i = 0; i < uidLen; i++) {
    if (uid[i] < 0x10) result += "0";
    result += String(uid[i], HEX);
  }
  result.toUpperCase();
  return result;
}

// ============================================================
// Consulta a API via HTTP GET
// GET /api/validar?matricula=XXXX HTTP/1.1
// Espera resposta JSON: {"valido": true} ou {"valido": false}
// Retorna true se válido, false em caso de erro ou inválido.
// ============================================================
bool consultarAPI(const String& matricula) {
  EthernetClient client;

  Serial.print(F("[API] Conectando a "));
  Serial.print(serverIP);
  Serial.print(F(":"));
  Serial.println(serverPort);

  if (!client.connect(serverIP, serverPort)) {
    Serial.println(F("[ERRO] Falha ao conectar na API!"));
    return false;
  }

  String path = String(apiPath) + "?matricula=" + matricula;

  client.print(F("GET "));
  client.print(path);
  client.println(F(" HTTP/1.1"));
  client.print(F("Host: "));
  client.println(serverIP);
  client.println(F("Connection: close"));
  client.println();

  Serial.print(F("[API] GET "));
  Serial.println(path);

  unsigned long timeout = millis();
  while (!client.available()) {
    if (millis() - timeout > 5000) {
      Serial.println(F("[ERRO] Timeout na resposta da API!"));
      client.stop();
      return false;
    }
  }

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

  String body = "";
  while (client.available()) {
    body += (char)client.read();
  }
  client.stop();

  Serial.print(F("[API] Body: "));
  Serial.println(body);

  StaticJsonDocument<128> doc;
  DeserializationError erro = deserializeJson(doc, body);

  if (erro) {
    Serial.print(F("[ERRO] JSON invalido: "));
    Serial.println(erro.c_str());
    return false;
  }

  bool resultado = false;
  if (doc.containsKey("valido")) {
    resultado = doc["valido"].as<bool>();
  } else if (doc.containsKey("valid")) {
    resultado = doc["valid"].as<bool>();
  } else {
    Serial.println(F("[AVISO] Chave 'valido' nao encontrada no JSON."));
  }

  return resultado;
}

void acenderLed(int pino) {
  apagarTodosLeds();
  digitalWrite(pino, HIGH);
}

void apagarTodosLeds() {
  digitalWrite(LED_VERDE,    LOW);
  digitalWrite(LED_AMARELO,  LOW);
  digitalWrite(LED_VERMELHO, LOW);
}
