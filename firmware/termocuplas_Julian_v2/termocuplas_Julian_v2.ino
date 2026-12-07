//======================= LIBRARIES =======================//

#include <WiFi.h>
#include <ETH.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <sys/time.h>
#include <Adafruit_MAX31856.h>

//====================== DEFINITIONS ======================//

// Placa MonitorSecadoras V2 (ESP32-S3-WROOM-1U-N8)

// SPI compartido (MAX31856 + W5500)
#define SPI_SCK       12
#define SPI_MISO      13
#define SPI_MOSI      11
#define TC_CS         9
#define TC_FAULT      47
#define W5500_CS      10
#define W5500_INT     14
#define W5500_RST     21

// Entradas 220 VAC aisladas (activas en LOW)
#define IN1_PIN       4    // Ventilador
#define IN2_PIN       5

// Salidas
#define RELAY_PIN     6
#define WDT_DONE_PIN  7
#define LED_NET       1    // D5: encendido con conexión, parpadea en cada envío
#define LED_ERR       38   // D6: falla de termopar o sin red
#define LED_IN1       39   // D7: refleja IN1
#define LED_IN2       40   // D8: refleja IN2

// RTC MCP7940N
#define I2C_SDA       8
#define I2C_SCL       18
#define RTC_ADDR      0x6F

// WiFi Definitions
// WIFI_SSID, WIFI_PASSWORD, AWS_ENDPOINT, DEVICE_CERT and PRIVATE_KEY are defined in secrets.h
// (copy secrets.example.h to secrets.h and fill it in; secrets.h is never committed)
#include "secrets.h"

// AWS Definitions
#define AWS_PORT      8883
#define THING_NAME    "ESP32-1"   // Cambiar en cada equipo: ESP32-1, ESP32-2, ESP32-3, ESP32-4
#define MQTT_TOPIC    "device/" THING_NAME "/telemetria"
#define REQUEST_TOPIC "device/" THING_NAME "/solicitar"

//======================== THINGS =========================//

Adafruit_MAX31856 thermocouple(TC_CS);
WiFiClientSecure wifiClient;
PubSubClient mqttClient(wifiClient);

//====================== CERTIFICATES =====================//

// Amazon Root CA 1
const char CA_CERT[] PROGMEM = R"EOF(
-----BEGIN CERTIFICATE-----
MIIDQTCCAimgAwIBAgITBmyfz5m/jAo54vB4ikPmljZbyjANBgkqhkiG9w0BAQsF
ADA5MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6
b24gUm9vdCBDQSAxMB4XDTE1MDUyNjAwMDAwMFoXDTM4MDExNzAwMDAwMFowOTEL
MAkGA1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJv
b3QgQ0EgMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALJ4gHHKeNXj
ca9HgFB0fW7Y14h29Jlo91ghYPl0hAEvrAIthtOgQ3pOsqTQNroBvo3bSMgHFzZM
9O6II8c+6zf1tRn4SWiw3te5djgdYZ6k/oI2peVKVuRF4fn9tBb6dNqcmzU5L/qw
IFAGbHrQgLKm+a/sRxmPUDgH3KKHOVj4utWp+UhnMJbulHheb4mjUcAwhmahRWa6
VOujw5H5SNz/0egwLX0tdHA114gk957EWW67c4cX8jJGKLhD+rcdqsq08p8kDi1L
93FcXmn/6pUCyziKrlA4b9v7LWIbxcceVOF34GfID5yHI9Y/QCB/IIDEgEw+OyQm
jgSubJrIqg0CAwEAAaNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC
AYYwHQYDVR0OBBYEFIQYzIU07LwMlJQuCFmcx7IQTgoIMA0GCSqGSIb3DQEBCwUA
A4IBAQCY8jdaQZChGsV2USggNiMOruYou6r4lK5IpDB/G/wkjUu0yKGX9rbxenDI
U5PMCCjjmCXPI6T53iHTfIUJrU6adTrCC2qJeHZERxhlbI1Bjjt/msv0tadQ1wUs
N+gDS63pYaACbvXy8MWy7Vu33PqUXHeeE6V/Uq2V8viTO96LXFvKWlJbYK8U90vv
o/ufQJVtMVT8QtPHRh8jrdkPSHCa2XV4cdFyQzR1bldZwgJcJmApzyMZFo6IQ6XU
5MsI+yMRQ+hDKXJioaldXgjUkK642M4UwtBV8ob2xJNDd2ZhwLnoQdeXeGADbkpy
rqXRfboQnoZsG4q5WTP468SQvvG5
-----END CERTIFICATE-----
)EOF";

//======================= VARIABLES =======================//

float tc_temp = NAN;
bool tc_fault = false;
bool switch_state = false;
time_t muestra_ts = 0;               // Hora en que se tomó la última muestra

volatile bool eth_connected = false;
bool using_wifi = false;
bool rtc_ok = false;

volatile bool solicitud = false;     // Llegó una orden de "solicitar temperatura"
volatile uint32_t latido = 0;        // Última vez que la tarea MQTT avanzó (para el watchdog)

TaskHandle_t ledTask = NULL;

//====================== PROTOTYPES =======================//

void onNetworkEvent(arduino_event_id_t event);
void onMqttMessage(char* topic, byte* payload, unsigned int length);
bool connectEthernet(void);
bool connectWiFi(void);
void connectNetwork(void);
bool networkConnected(void);
void connectMQTT(void);
bool rtcRead(void);
void rtcWrite(void);

static void readProcess(void* pvParameters);
static void mqttPublish(void* pvParameters);
static void ledBlink   (void* pvParameters);

//======================= MAIN CODE =======================//

void setup()
{
  Serial.begin(115200);

  // Watchdog externo TPL5010
  pinMode(WDT_DONE_PIN, OUTPUT);
  digitalWrite(WDT_DONE_PIN, LOW);

  // Entradas
  pinMode(IN1_PIN, INPUT);           // pull-up de 47k en la placa
  pinMode(IN2_PIN, INPUT);
  pinMode(TC_FAULT, INPUT_PULLUP);

  // Salidas
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);
  pinMode(LED_NET, OUTPUT);
  pinMode(LED_ERR, OUTPUT);
  pinMode(LED_IN1, OUTPUT);
  pinMode(LED_IN2, OUTPUT);
  digitalWrite(LED_NET, LOW);
  digitalWrite(LED_ERR, LOW);

  // Chip selects en alto antes de iniciar el SPI
  pinMode(TC_CS, OUTPUT);
  digitalWrite(TC_CS, HIGH);
  pinMode(W5500_CS, OUTPUT);
  digitalWrite(W5500_CS, HIGH);
  SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI);

  // RTC: si tiene hora válida, se usa hasta que llegue la hora de internet
  setenv("TZ", "<-05>5", 1);
  tzset();
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.beginTransmission(RTC_ADDR);
  rtc_ok = (Wire.endTransmission() == 0);
  if (rtc_ok && rtcRead())
    Serial.println("Hora tomada del RTC");
  else
    Serial.println("RTC sin hora válida");

  // Termopar tipo K
  if (thermocouple.begin())
  {
    thermocouple.setThermocoupleType(MAX31856_TCTYPE_K);
    thermocouple.setNoiseFilter(MAX31856_NOISE_FILTER_60HZ);
    thermocouple.setConversionMode(MAX31856_CONTINUOUS);
    Serial.println("MAX31856 OK");
  }
  else
  {
    Serial.println("MAX31856 no responde");
  }

  // Ethernet W5500 sobre el mismo SPI
  Network.onEvent(onNetworkEvent);
  for (int i = 0; i < 3; i++)
  {
    if (ETH.begin(ETH_PHY_W5500, 1, W5500_CS, W5500_INT, W5500_RST, SPI))
    {
      Serial.println("Ethernet begin OK");
      break;
    }
    Serial.println("Ethernet begin failed, retrying...");
    delay(1000);
  }

  // TLS Certificates
  wifiClient.setCACert(CA_CERT);
  wifiClient.setCertificate(DEVICE_CERT);
  wifiClient.setPrivateKey(PRIVATE_KEY);

  // MQTT Server
  mqttClient.setServer(AWS_ENDPOINT, AWS_PORT);
  mqttClient.setBufferSize(512);
  mqttClient.setCallback(onMqttMessage);

  latido = millis();

  // Tasks
  xTaskCreate(ledBlink,    "LED Blink",    3072, NULL, 2, &ledTask);
  xTaskCreate(readProcess, "Read Process", 4096, NULL, 3, NULL);
  xTaskCreate(mqttPublish, "MQTT Publish", 8192, NULL, 3, NULL);
  vTaskDelete(NULL);
}

void loop()
{
}

//======================== FUNCTIONS ======================//

void onNetworkEvent(arduino_event_id_t event)
{
  switch (event)
  {
    case ARDUINO_EVENT_ETH_GOT_IP:
      eth_connected = true;
      break;

    case ARDUINO_EVENT_ETH_LOST_IP:
    case ARDUINO_EVENT_ETH_DISCONNECTED:
    case ARDUINO_EVENT_ETH_STOP:
      eth_connected = false;
      break;

    default:
      break;
  }
}

// Cualquier mensaje en REQUEST_TOPIC pide un envío inmediato
void onMqttMessage(char* topic, byte* payload, unsigned int length)
{
  Serial.println("Request received");
  solicitud = true;
}

bool connectEthernet()
{
  Serial.print("Connecting to Ethernet");
  for (int i = 0; i < 20 && !eth_connected; i++)
  {
    latido = millis();
    vTaskDelay(pdMS_TO_TICKS(500));
    Serial.print(".");
  }

  if (eth_connected)
  {
    Serial.print("\nEthernet connected, IP: ");
    Serial.println(ETH.localIP());
    return true;
  }

  Serial.println("\nEthernet not available");
  return false;
}

bool connectWiFi()
{
  Serial.print("Connecting to WiFi");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++)
  {
    latido = millis();
    vTaskDelay(pdMS_TO_TICKS(500));
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.print("\nWiFi connected, IP: ");
    Serial.println(WiFi.localIP());
    return true;
  }

  Serial.println("\nWiFi not available");
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  return false;
}

// Prioridad: Ethernet, si falla WiFi, y se repite hasta conectar
void connectNetwork()
{
  while (1)
  {
    if (connectEthernet())
    {
      using_wifi = false;
      break;
    }

    if (connectWiFi())
    {
      using_wifi = true;
      break;
    }
  }

  // Hora de internet (Lima, UTC-5) y copia al RTC
  configTzTime("<-05>5", "pool.ntp.org", "time.google.com");
  struct tm t;
  latido = millis();
  if (getLocalTime(&t, 10000) && t.tm_year > 120)
  {
    Serial.println(&t, "Time synced: %Y-%m-%d %H:%M:%S");
    if (rtc_ok) rtcWrite();
  }
  else
  {
    Serial.println("Time not synced yet");
  }
}

bool networkConnected()
{
  if (using_wifi)
    return WiFi.status() == WL_CONNECTED;

  return eth_connected;
}

void connectMQTT()
{
  while (!mqttClient.connected())
  {
    latido = millis();

    if (!networkConnected())
      connectNetwork();

    Serial.print("Connecting to AWS IoT...");
    if (mqttClient.connect(THING_NAME))
    {
      Serial.println("connected");
      mqttClient.subscribe(REQUEST_TOPIC);
    }
    else
    {
      Serial.printf("Failed, error: %d. Retrying in 5s\n", mqttClient.state());
      vTaskDelay(pdMS_TO_TICKS(5000));
    }
  }
}

//========================= RTC ===========================//

byte bcd2dec(byte v) { return (v >> 4) * 10 + (v & 0x0F); }
byte dec2bcd(byte v) { return ((v / 10) << 4) | (v % 10); }

// Lee la hora del MCP7940N y la pone en el reloj del ESP32. Devuelve false si no es válida
bool rtcRead()
{
  Wire.beginTransmission(RTC_ADDR);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(RTC_ADDR, 7) != 7) return false;

  byte r[7];
  for (int i = 0; i < 7; i++) r[i] = Wire.read();

  if (!(r[3] & 0x20)) return false;                 // oscilador detenido

  struct tm t = {};
  t.tm_sec  = bcd2dec(r[0] & 0x7F);
  t.tm_min  = bcd2dec(r[1] & 0x7F);
  t.tm_hour = bcd2dec(r[2] & 0x3F);
  t.tm_mday = bcd2dec(r[4] & 0x3F);
  t.tm_mon  = bcd2dec(r[5] & 0x1F) - 1;
  t.tm_year = bcd2dec(r[6]) + 100;
  if (t.tm_year < 125) return false;                // año menor a 2025: hora no válida

  time_t ts = mktime(&t);                           // hora local de Lima
  struct timeval tv = { ts, 0 };
  settimeofday(&tv, NULL);
  return true;
}

// Guarda la hora actual del ESP32 en el MCP7940N
void rtcWrite()
{
  time_t now = time(NULL);
  struct tm t;
  localtime_r(&now, &t);

  Wire.beginTransmission(RTC_ADDR);
  Wire.write(0x00);
  Wire.write(0x00);                                 // detener oscilador para escribir
  Wire.endTransmission();
  vTaskDelay(pdMS_TO_TICKS(5));

  Wire.beginTransmission(RTC_ADDR);
  Wire.write(0x01);
  Wire.write(dec2bcd(t.tm_min));
  Wire.write(dec2bcd(t.tm_hour));                   // 24 h
  Wire.write(0x08 | (t.tm_wday + 1));               // VBATEN = pila habilitada
  Wire.write(dec2bcd(t.tm_mday));
  Wire.write(dec2bcd(t.tm_mon + 1));
  Wire.write(dec2bcd(t.tm_year - 100));
  Wire.endTransmission();

  Wire.beginTransmission(RTC_ADDR);
  Wire.write(0x00);
  Wire.write(0x80 | dec2bcd(t.tm_sec));             // arrancar oscilador
  Wire.endTransmission();
  Serial.println("RTC actualizado");
}

//========================= TASKS =========================//

// Lectura de temperatura y entradas
static void readProcess(void* pvParameters)
{
  while (1)
  {
    float t = thermocouple.readThermocoupleTemperature();
    uint8_t f = thermocouple.readFault();

    tc_fault = (f & (MAX31856_FAULT_OPEN | MAX31856_FAULT_OVUV)) != 0;
    tc_temp = tc_fault ? NAN : t;

    // IN1 = ventilador (LOW = hay 220 VAC)
    switch_state = (digitalRead(IN1_PIN) == LOW);

    muestra_ts = time(NULL);

    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// Envío a AWS IoT Core (cada 60 s o al recibir una solicitud)
static void mqttPublish(void* pvParameters)
{
  connectNetwork();
  connectMQTT();

  uint32_t ultimo_envio = millis() - 60000;   // primer envío inmediato

  while (1)
  {
    latido = millis();

    // Si estamos en WiFi y vuelve el Ethernet, regresar a Ethernet
    if (using_wifi && eth_connected)
    {
      Serial.println("Ethernet available, leaving WiFi");
      mqttClient.disconnect();
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
      using_wifi = false;
    }

    if (!networkConnected())
    {
      Serial.println("Network lost");
      mqttClient.disconnect();
      connectNetwork();
    }

    if (!mqttClient.connected())
      connectMQTT();

    mqttClient.loop();

    if (solicitud || millis() - ultimo_envio >= 60000)
    {
      solicitud = false;
      ultimo_envio = millis();

      StaticJsonDocument<256> doc;
      doc["device_id"]   = THING_NAME;
      doc["temperatura"] = tc_temp;           // null si el termopar falla
      doc["interruptor"] = switch_state;

      time_t ts = muestra_ts;
      if (ts > 1700000000)
      {
        char hora[20];
        struct tm t;
        localtime_r(&ts, &t);
        strftime(hora, sizeof(hora), "%Y-%m-%d %H:%M:%S", &t);
        doc["hora_muestra"] = hora;
      }

      char payload[256];
      serializeJson(doc, payload);

      if (mqttClient.publish(MQTT_TOPIC, payload))
      {
        Serial.printf("Published: %s\n", payload);
        xTaskNotifyGive(ledTask);
      }
      else
      {
        Serial.println("Publish failed");
      }
    }

    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

// LEDs y watchdog
static void ledBlink(void* pvParameters)
{
  uint32_t ultimo_wdt = 0;

  while (1)
  {
    bool red = networkConnected() && mqttClient.connected();

    digitalWrite(LED_NET, red);
    digitalWrite(LED_ERR, tc_fault || !networkConnected());
    digitalWrite(LED_IN1, digitalRead(IN1_PIN) == LOW);
    digitalWrite(LED_IN2, digitalRead(IN2_PIN) == LOW);

    // Watchdog: solo se alimenta si la tarea MQTT sigue avanzando (máx. 60 s sin avanzar)
    if (millis() - ultimo_wdt >= 10000 && millis() - latido < 60000)
    {
      ultimo_wdt = millis();
      digitalWrite(WDT_DONE_PIN, HIGH);
      delayMicroseconds(100);
      digitalWrite(WDT_DONE_PIN, LOW);
    }

    // En cada envío, NET se apaga un instante (parpadeo)
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100)))
    {
      digitalWrite(LED_NET, LOW);
      vTaskDelay(pdMS_TO_TICKS(300));
    }
  }
}