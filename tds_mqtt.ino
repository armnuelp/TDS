#include <WiFi.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <EEPROM.h>
#include "GravityTDS.h"
#include <PubSubClient.h>
#include <WiFiClientSecure.h>

//konfigurasi lcd dan sensor
//nama variable buebas just for name
#define TdsSensorPin 32
#define SDA_PIN 21
#define SCL_PIN 22
#define pompa 26   // sesuaikan dengan pin relay kalian

LiquidCrystal_I2C lcd(0x27, 16, 2);
GravityTDS gravityTds;

float temperature = 25.0;  // kalau ada sensor suhu, update nilai ini untuk meningkatkan keakurasian sensor.
float tdsValue = 0;
unsigned long lastMqttTry;

//membuat esp32 terkoneksi internet, supaya dapat mengirim data ke website (fuxa)
//kalo ada internet, please konfig sesuai internet kalian (hotspot)
const char* WIFI_SSID     = "SY";
const char* WIFI_PASSWORD = "12345678";

//CLOUD MQTT
const char* MQTT_SERVER = "broker.emqx.io";
const uint16_t MQTT_PORT = 1883;

//TOPIC MQTT
const char* TOPIC_TDS_JSON = "sensor/tds/telemetry"; // JSON (tds, adc, v, temp)
const char* TOPIC_TDS_PPM  = "smk/atph/tds_ppm_2 ";       // angka ppm saja (mudah chart)

// ====== MQTT CLIENT ======
WiFiClient net;
PubSubClient client(net);

unsigned long lastUpdate = 0;

// ---- WiFi connect (pakai timeout supaya tidak WDT) ----
bool connectWiFi(unsigned long timeoutMs = 20000) {
  if (WiFi.status() == WL_CONNECTED) return true;

  Serial.print("Connecting WiFi: ");
  Serial.println(WIFI_SSID);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
    yield();
    if (millis() - start > timeoutMs) {
      Serial.println("\nWiFi timeout!");
      return false;
    }
  }

  Serial.println("\nWiFi connected!");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());
  return true;
}

//MQTT connect (retry terbatas)
void mqttReconnectNonBlocking() {
  if (client.connected()) return;

  // coba connect tiap 5 detik sekali (biar loop tidak nge-freeze)
  if (millis() - lastMqttTry < 5000) return;
  lastMqttTry = millis();

  Serial.print("Connecting MQTT...");
  if (client.connect("esp32-rtc")) {
    Serial.println("OK");
  } else {
    Serial.print("FAIL, state=");
    Serial.println(client.state());
  }
}

void setup() {
  Serial.begin(115200);

  // I2C LCD
  Wire.begin(SDA_PIN, SCL_PIN);
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("TDS Meter ESP32");
  lcd.setCursor(0, 1); lcd.print("Init...");
  delay(800);
  pinMode(pompa,OUTPUT);
  // EEPROM (ESP32)
  EEPROM.begin(64);

  // ADC ESP32
  analogReadResolution(12);
  analogSetPinAttenuation(TdsSensorPin, ADC_11db);

  // GravityTDS
  gravityTds.setPin(TdsSensorPin);
  gravityTds.setAref(3.3);
  gravityTds.setAdcRange(4096);
  gravityTds.begin();

  //net.setInsecure();

  // Connect awal
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("WiFi connect..");
  if (!connectWiFi()) {
    lcd.setCursor(0, 1); lcd.print("WiFi FAIL");
    delay(2000);
    ESP.restart();
  }

  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("MQTT connect..");
  client.setServer(MQTT_SERVER, MQTT_PORT);

  lcd.clear();
}

void loop() {
  // jaga koneksi WiFi/MQTT
  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi();
  }
  if (WiFi.status() == WL_CONNECTED && !client.connected()) {
    mqttReconnectNonBlocking();
  }
  client.loop();

  //non block 
  if (millis() - lastUpdate >= 1000) {
    lastUpdate = millis();

    // baca ADC & volt 
    int adc = analogRead(TdsSensorPin);
    float v = adc * (3.3f / 4095.0f);

    // hitung TDS
    gravityTds.setTemperature(temperature);
    gravityTds.update();
    tdsValue = gravityTds.getTdsValue();

    //lcd
    lcd.setCursor(0, 0);
    lcd.print("KELOMPOK 1");
    lcd.setCursor(0, 1);
    lcd.print("TDS:");
    lcd.setCursor(4, 1);
    char line1[17];
    snprintf(line1, sizeof(line1), "%4.0f ppm     ", tdsValue);
    lcd.print(line1);
    lcd.setCursor(0, 2);
    lcd.print("smk/atph/tds_ppm_1");


    // if(tdsValue > 200)                 //contoh kode untuk eksekusi aktuator dengan parameter nilai tds sensor !!!
    // {
    //   digitalWrite(pompa, HIGH);
    //   Serial.println("POMPA AKTIF");
    //   lcd.setCursor(0, 2);
    //   lcd.print("POMPA AKTIF");
    // }

    if (client.connected()) {
            // ppm saja (string)
      char ppmStr[16];
      snprintf(ppmStr, sizeof(ppmStr), "tds_ppm : %.0f", tdsValue);
      client.publish(TOPIC_TDS_PPM, ppmStr, true);
    }
    Serial.printf("ADC=%d V=%.3f TDS=%.0f ppm\n", adc, v, tdsValue);
  }
}
