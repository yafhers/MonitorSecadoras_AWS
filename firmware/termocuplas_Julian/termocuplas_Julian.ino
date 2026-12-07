//======================= LIBRARIES =======================//

#include <WiFi.h>
#include <ETH.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include "max6675.h"

//====================== DEFINITIONS ======================//

// MAX6675 pinout
#define MAX6675_MISO  19 
#define MAX6675_CS    22
#define MAX6675_CLK   18

// W5500 pinout
#define W5500_SCK     14
#define W5500_MISO    25
#define W5500_MOSI    26
#define W5500_CS      32

// Switch pinout
#define SWITCH_PIN    34

// LED pinout
#define LED_PIN         23   // D3: parpadea en cada envío a AWS
#define STATUS_LED_PIN  2    // LED del DevKit: encendido mientras hay conexión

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

MAX6675 thermocouple(MAX6675_CLK, MAX6675_CS, MAX6675_MISO);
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

float max6675_temp = 0.0f;
bool switch_state = false;
time_t muestra_ts = 0;               // Hora en que se tomó la última muestra

volatile bool eth_connected = false;
bool using_wifi = false;

volatile bool solicitud = false;     // Llegó una orden de "solicitar temperatura"

TaskHandle_t ledTask = NULL;

//====================== PROTOTYPES =======================//

// Function Prototypes
void onNetworkEvent(arduino_event_id_t event);
void onMqttMessage(char* topic, byte* payload, unsigned int length);
bool connectEthernet(void);
bool connectWiFi(void);
void connectNetwork(void);
bool networkConnected(void);
void connectMQTT(void);

// Task Prototypes
static void readProcess(void* pvParameters);
static void mqttPublish  (void* pvParameters);
static void ledBlink     (void* pvParameters);

//======================= MAIN CODE =======================//

// Void Setup
void setup() 
{
  // Serial initialization
  Serial.begin(115200);

  // Switch Configuration
  pinMode(SWITCH_PIN, INPUT);

  // LED Configuration
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, LOW);

  // Ethernet W5500 (sin INT ni RST conectados)
  Network.onEvent(onNetworkEvent);
  delay(500);
  for (int i = 0; i < 3; i++)
  {
    if (ETH.begin(ETH_PHY_W5500, 1, W5500_CS, -1, -1, SPI3_HOST, W5500_SCK, W5500_MISO, W5500_MOSI))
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

  // Tasks
  xTaskCreate(ledBlink,     "LED Blink",     2048, NULL, 2, &ledTask);
  xTaskCreate(readProcess,  "Read Process",  4096, NULL, 3, NULL);
  xTaskCreate(mqttPublish,  "MQTT Publish",  8192, NULL, 3, NULL);
  vTaskDelete(NULL);
}

// Void Loop
void loop() 
{
}

//======================== FUNCTIONS ======================//

// Ethernet events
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

// Mensaje recibido por MQTT: cualquier mensaje en REQUEST_TOPIC pide un envío inmediato
void onMqttMessage(char* topic, byte* payload, unsigned int length)
{
  Serial.println("Request received");
  solicitud = true;
}

// Espera hasta ~10 s a que el Ethernet obtenga IP
bool connectEthernet()
{
  Serial.print("Connecting to Ethernet");
  for (int i = 0; i < 20 && !eth_connected; i++)
  {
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

// Intenta WiFi hasta ~15 s
bool connectWiFi()
{
  Serial.print("Connecting to WiFi");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++)
  {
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

  // Sincronizar la hora por internet (hora de Lima, UTC-5)
  configTzTime("<-05>5", "pool.ntp.org", "time.google.com");
  struct tm t;
  if (getLocalTime(&t, 10000))
    Serial.println(&t, "Time synced: %Y-%m-%d %H:%M:%S");
  else
    Serial.println("Time not synced yet");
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
    // Si se cayó la red, primero recuperarla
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

//========================= TASKS =========================//

// Task: Reading temperature and switch
static void readProcess(void* pvParameters)
{
  while(1)
  {
    // Read temperature from MAX6675
    max6675_temp = thermocouple.readCelsius();

    // Read switch state
    switch_state = !digitalRead(SWITCH_PIN);

    // Hora de la muestra
    muestra_ts = time(NULL);

    // Delay between readings
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// Task: Send Data to AWS IOT Core (cada 60 s o al recibir una solicitud)
static void mqttPublish(void* pvParameters)
{
  connectNetwork();
  connectMQTT();

  uint32_t ultimo_envio = millis() - 60000;   // Para que el primer envío sea inmediato

  while (1)
  {
    // Si estamos en WiFi y vuelve el Ethernet, regresar a Ethernet
    if (using_wifi && eth_connected)
    {
      Serial.println("Ethernet available, leaving WiFi");
      mqttClient.disconnect();
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
      using_wifi = false;
    }

    // Si se cayó la red actual, reconectar (prioridad Ethernet)
    if (!networkConnected())
    {
      Serial.println("Network lost");
      mqttClient.disconnect();
      connectNetwork();
    }

    if (!mqttClient.connected())
      connectMQTT();

    // Mantiene viva la conexión y recibe las solicitudes
    mqttClient.loop();

    if (solicitud || millis() - ultimo_envio >= 60000)
    {
      solicitud = false;
      ultimo_envio = millis();

      // Build JSON payload
      StaticJsonDocument<256> doc;
      doc["device_id"]    = THING_NAME;
      doc["temperatura"]  = max6675_temp;
      doc["interruptor"]  = switch_state;

      // Hora de la muestra (solo si el reloj ya está sincronizado)
      time_t ts = muestra_ts;
      if (ts > 1700000000)
      {
        char hora[20];
        strftime(hora, sizeof(hora), "%Y-%m-%d %H:%M:%S", localtime(&ts));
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

// Task: LED blink
static void ledBlink(void* pvParameters)
{
  while(1)
  {
    // LED del DevKit encendido mientras haya conexión
    digitalWrite(STATUS_LED_PIN, networkConnected());

    // Si hubo un envío, encender D3 medio segundo
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100)))
    {
      digitalWrite(LED_PIN, HIGH);
      vTaskDelay(pdMS_TO_TICKS(500));
      digitalWrite(LED_PIN, LOW);
    }
  }
}