#include <WiFi.h>
#include <espMqttClient.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include "s8_uart.h"

#define S8_RXD 25
#define S8_TXD 26

#define I2C_SDA 33
#define I2C_SCL 32

//#define SEALEVELPRESSURE_HPA (1013.25)

HardwareSerial S8_serial(2);
S8_UART *sensor_S8;
S8_sensor sensor;

TwoWire I2CBME = TwoWire(0);
Adafruit_BME280 bme;

unsigned long delayTime;

const char* ssid     = "EMCWifi";
const char* password = "bulmeemcwifi";

espMqttClient mqttClient;

const char* broker      = "192.168.1.210";
const int   port        = 1883;

// Topics 
const char* topic_temp    = "esp/temperatur";
const char* topic_feuchte = "esp/luftfeuchtigkeit";
const char* topic_druck = "esp/luftdruck";
const char* topic_co2 = "esp/co2";
const char* topic_co2_ppm = "esp/co2_ppm";


const char* topic_will    = "getrennteVerbindung";
const char* willPayload   = "getrennt";   // muss für die gesamte Laufzeit existieren

// Intervall
const unsigned long interval = 5000;
unsigned long previousMillis = 0;
unsigned long lastReconnectAttempt = 0;

// Startwerte
float temperatur       = 21.4;
float luftfeuchtigkeit = 50.0;
float luftdruck = 1000;
int co2 = 400;
const char* co2_qualitat = "UNKNOWN";

void onMqttConnect(bool sessionPresent) {
  Serial.println("MQTT verbunden!");
  if (sessionPresent) Serial.println("  (Session wiederhergestellt)");
  mqttClient.publish("esp/online", 1, true, "online");
  Serial.println("----------------------------------------");
}

void onMqttDisconnect(espMqttClientTypes::DisconnectReason reason) {
  Serial.print("MQTT getrennt! Grund: ");
  Serial.println(static_cast<int>(reason));
}

void setup() {
  Serial.begin(115200);
  delay(200);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  Serial.print("Verbinde mit WLAN ");
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }
  Serial.println("\nWLAN verbunden!");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());

    // Wait port is open or timeout
  int i = 0;
  while (!Serial && i < 50) {
    delay(10);
    i++;
  }

    // Initialize S8 sensor
  S8_serial.begin(S8_BAUDRATE, SERIAL_8N1, S8_RXD, S8_TXD);
  sensor_S8 = new S8_UART(S8_serial);

  // Check if S8 is available
  sensor_S8->get_firmware_version(sensor.firm_version);
  int len = strlen(sensor.firm_version);
  if (len == 0) {
      Serial.println("SenseAir S8 CO2 sensor not found!");
      while (1) { delay(1); };
  }

  // Show basic S8 sensor info
  Serial.println(">>> SenseAir S8 NDIR CO2 sensor <<<");
  printf("Firmware version: %s\n", sensor.firm_version);
  sensor.sensor_id = sensor_S8->get_sensor_ID();
  Serial.print("Sensor ID: 0x"); printIntToHex(sensor.sensor_id, 4); Serial.println("");

  Serial.println("Setup done!");
  Serial.flush();

  // Countdown waiting outside
  Serial.println("Now, you put the sensor outside and wait.");
  Serial.println("Countdown begins...");
  unsigned int seconds = 5;
  while (seconds > 0) {
    printf("Time remaining: %d minutes %d seconds\n", seconds / 60, seconds % 60);
    delay(1000);
    seconds--;
  }
  Serial.println("Time reamining: 0 minutes 0 seconds");

  // Start manual calibration
  Serial.println("Starting manual calibration...");
  if (!sensor_S8->manual_calibration()) {
    Serial.println("Error setting manual calibration!");
    while (1) { delay(10); }
  }

  // ─────── MQTT konfigurieren ───────
  mqttClient.setServer(broker, port);
  mqttClient.setClientId("ESP_Sensor_Simulator");
  mqttClient.setKeepAlive(60);

  // Last Will (QoS 1, retain true)
  mqttClient.setWill(topic_will, 1, true, willPayload);

  // Callbacks
  mqttClient.onConnect(onMqttConnect);
  mqttClient.onDisconnect(onMqttDisconnect);

  // Zufallsgenerator initialisieren
  randomSeed(millis());

  // Verbindung starten (asynchron)
  if (!mqttClient.connect()) {
    Serial.println("MQTT connect() fehlgeschlagen!");
  } else {
    Serial.println("MQTT-Verbindungsversuch gestartet...");
  }

  Serial.println("----------------------------------------");

  Serial.println(F("BME280 test"));
  I2CBME.begin(I2C_SDA, I2C_SCL, 100000);

  bool status;

  // default settings
  // (you can also pass in a Wire library object like &Wire2)
  status = bme.begin(0x76, &I2CBME);  
  if (!status) {
    Serial.println("Could not find a valid BME280 sensor, check wiring!");
    while (1);
  }

  Serial.println("-- Default Test --");
  delayTime = 1000;

  Serial.println();

}


void loop() {
  mqttClient.loop();                     // unbedingt regelmäßig aufrufen!

  unsigned long now = millis();

  // Nur alle 5 Sekunden messen/publishen
  if (now - previousMillis < interval) {
    return;
  }
  previousMillis = now;
  // ─────── Reconnect-Logik (alle 10 Sekunden Versuch) ───────
  if (!mqttClient.connected()) {
    if (now - lastReconnectAttempt >= 10000) {
      lastReconnectAttempt = now;
      Serial.println("MQTT nicht verbunden → versuche Reconnect...");
      mqttClient.connect();
    }
    return;   // nichts publishen
  }

  temperatur       = bme.readTemperature();
  luftfeuchtigkeit = bme.readHumidity();
  luftdruck        = bme.readPressure() / 100.0F;
  co2              = sensor_S8->get_co2();

if (co2 <= 0) {
    co2_qualitat = "UNKNOWN";
} else if (co2 < 400) {
    co2_qualitat = "EXCELLENT";
} else if (co2 < 800) {
    co2_qualitat = "GOOD";
} else if (co2 < 1000) {
    co2_qualitat = "FAIR";
} else if (co2 < 1500) {
    co2_qualitat = "INFERIOR";
} else {
    co2_qualitat = "POOR";
}


  // Auf 1 Nachkommastelle
  char tempStr[10];
  char humStr[10];
  char presStr[10];
  char co2Str[10];
  snprintf(tempStr, sizeof(tempStr), "%.1f", temperatur);
  snprintf(humStr,  sizeof(humStr),  "%.1f", luftfeuchtigkeit);
  snprintf(presStr,  sizeof(presStr),  "%.1f", luftdruck);
  snprintf(co2Str,  sizeof(co2Str), "%d", co2);


  // ─────── Publish (QoS 1, no retain) ───────
  mqttClient.publish(topic_temp,    1, false, tempStr);
  mqttClient.publish(topic_feuchte, 1, false, humStr);
  mqttClient.publish(topic_druck, 1, false, presStr);
  mqttClient.publish(topic_co2_ppm, 1, false, co2Str);
  mqttClient.publish(topic_co2, 1, false, co2_qualitat);

}