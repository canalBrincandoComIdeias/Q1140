// ============================================================
// ESP32-C3 + DHT11 → MQTT (Home Assistant)
// v2 — com reconexão automática de WiFi e MQTT
// ============================================================

#include <WiFi.h>
#include <PubSubClient.h>
#include <DHTesp.h>
#include "senhas.h"

// ------- CONFIGURAÇÕES — edite aqui -------
//const char* WIFI_SSID     = "SUA_REDE_WIFI";
//const char* WIFI_PASSWORD = "SUA_SENHA_WIFI";

const char* MQTT_BROKER   = "homeassistant.local";
const int   MQTT_PORT     = 1883;
//const char* MQTT_USER     = "mqtt_user";
//const char* MQTT_PASSWORD = "mqtt_pass";

const char* TOPIC_TEMP    = "casa/sala/temperatura";
const char* TOPIC_HUMID   = "casa/sala/umidade";
const char* CLIENT_ID     = "esp32c3-sala";

const int   DHT_PIN       = 4;
const long  INTERVAL_MS   = 10000;   // intervalo de publicação
const long  RECONECT_MS   = 5000;    // intervalo entre tentativas de reconexão

const char* DISCOVERY_TEMP  = "homeassistant/sensor/esp32c3_sala/temperatura/config";
const char* DISCOVERY_HUMID = "homeassistant/sensor/esp32c3_sala/umidade/config";
// ------------------------------------------

DHTesp       dht;
WiFiClient   wifiClient;
PubSubClient mqtt(wifiClient);

unsigned long lastPublish  = 0;
unsigned long lastReconect = 0;

// ------- Verifica e reconecta o WiFi (sem bloquear o loop) -------
void verificarWifi() {
  if (WiFi.status() == WL_CONNECTED) return; // tudo certo, sai

  unsigned long agora = millis();
  if (agora - lastReconect < RECONECT_MS) return; // aguarda intervalo
  lastReconect = agora;

  Serial.println("WiFi desconectado! Tentando reconectar...");
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  // Aguarda até 8s sem bloquear outras tarefas
  unsigned long inicio = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - inicio < 8000) {
    delay(200);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi reconectado! IP: " + WiFi.localIP().toString());
  } else {
    Serial.println("\nFalhou. Tentará novamente em breve.");
  }
}

// ------- Verifica e reconecta o MQTT (sem bloquear o loop) -------
void verificarMQTT() {
  if (!mqtt.connected()) {
    unsigned long agora = millis();
    if (agora - lastReconect < RECONECT_MS) return;
    lastReconect = agora;

    Serial.print("Reconectando ao MQTT...");
    if (mqtt.connect(CLIENT_ID, MQTT_USER, MQTT_PASSWORD)) {
      Serial.println(" ok!");
    } else {
      Serial.print(" falhou. rc=");
      Serial.println(mqtt.state());
    }
  }
}

// Registra os tópicos no Home Assistant
void publicarDiscovery() {
  // --- Temperatura ---
  String payloadTemp = R"({
    "name": "Temperatura Sala",
    "state_topic": "casa/sala/temperatura",
    "unit_of_measurement": "°C",
    "device_class": "temperature",
    "unique_id": "esp32c3_sala_temp",
    "suggested_area": "Sala"
  })";   //"suggested_area": "Sala"

  mqtt.setBufferSize(512); // payload do discovery é maior que o padrão
  mqtt.publish(DISCOVERY_TEMP, payloadTemp.c_str(), true); // true = retained!

  // --- Umidade ---
  String payloadHumid = R"({
    "name": "Umidade Sala",
    "state_topic": "casa/sala/umidade",
    "unit_of_measurement": "%",
    "device_class": "humidity",
    "unique_id": "esp32c3_sala_humid",
    "suggested_area": "Sala de estar"
  })";  //"suggested_area": "Sala"

  mqtt.publish(DISCOVERY_HUMID, payloadHumid.c_str(), true); // true = retained!

  Serial.println("MQTT Discovery publicado!");
}

// ------- Setup -------
void setup() {
  Serial.begin(115200);
  dht.setup(DHT_PIN, DHTesp::DHT11);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Conectando ao WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConectado! IP: " + WiFi.localIP().toString());

  mqtt.setServer(MQTT_BROKER, MQTT_PORT);

  // Conecta e já publica o discovery
  if (mqtt.connect(CLIENT_ID, MQTT_USER, MQTT_PASSWORD)) {
    publicarDiscovery(); 
  }
}

// ------- Loop -------
void loop() {
  verificarWifi();  // 1º: garante que o WiFi está vivo

  if (WiFi.status() == WL_CONNECTED) {
    verificarMQTT();  // 2º: só tenta MQTT se o WiFi estiver ok
    mqtt.loop();
  }

  unsigned long agora = millis();
  if (agora - lastPublish >= INTERVAL_MS) {
    lastPublish = agora;

    // Só publica se ambas as conexões estiverem ativas
    if (WiFi.status() == WL_CONNECTED && mqtt.connected()) {
      TempAndHumidity dados = dht.getTempAndHumidity();

      if (dht.getStatus() == DHTesp::ERROR_NONE) {
        char bufTemp[8];
        char bufHumid[8];
        dtostrf(dados.temperature, 4, 1, bufTemp);
        dtostrf(dados.humidity,    4, 1, bufHumid);

        mqtt.publish(TOPIC_TEMP,  bufTemp);
        mqtt.publish(TOPIC_HUMID, bufHumid);

        Serial.printf("Publicado → Temp: %s°C | Umidade: %s%%\n", bufTemp, bufHumid);
      } else {
        Serial.println("Erro na leitura do DHT11 — pulando publicação");
      }
    } else {
      Serial.println("Sem conexão — publicação adiada.");
    }
  }
}