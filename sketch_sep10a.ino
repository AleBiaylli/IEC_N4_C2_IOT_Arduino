#include "Config.h"

#if defined(ESP32)
// =========================================================================
// IMPLEMENTACIÓN PARA ESP32-WROOM-32 (PUNTO DE ACCESO WI-FI + API ANDROID)
// =========================================================================
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>

// Nombre y clave de la red Wi-Fi del ESP32 (la clave DEBE tener mínimo 8 caracteres)
const char* AP_SSID ="Cesar_se_la_come";
const char* AP_PASS = "biaylli2026";

WebServer server(80);
WiFiUDP udp;
const uint16_t DISCOVERY_PORT = 4210;

int tempC = 0;
int humPct = 0;
int soilPct = 0;
int fanState = 0;
int waterState = 0;
bool sensorOk = false;
unsigned long lastFrameMs = 0;
unsigned long lastCloudPostMs = 0;

void parseArduinoFrame(String line) {
  line.trim();
  if (line == "ERR:DHT11") {
    sensorOk = false;
    return;
  }
  if (!line.startsWith("T:") || line.indexOf(",H:") < 0) {
    return;
  }

  int idxT = line.indexOf("T:");
  int idxH = line.indexOf(",H:");
  int idxS = line.indexOf(",S:");
  int idxF = line.indexOf(",F:");
  int idxW = line.indexOf(",W:");

  if (idxT >= 0 && idxH > idxT && idxS > idxH && idxF > idxS && idxW > idxF) {
    tempC = line.substring(idxT + 2, idxH).toInt();
    humPct = line.substring(idxH + 3, idxS).toInt();
    soilPct = line.substring(idxS + 3, idxF).toInt();
    fanState = line.substring(idxF + 3, idxW).toInt();
    waterState = line.substring(idxW + 3).toInt();
    sensorOk = true;
    lastFrameMs = millis();
  }
}

void sendCommandToArduino(String cmd) {
  Serial2.println(cmd);
  delay(280);
  Serial2.println(cmd);
  Serial.println("[App Android -> Arduino] Comando: " + cmd);
}

void enviarNubeHTTP() {
  if (!ENABLE_CLOUD_POST || WiFi.status() != WL_CONNECTED || !sensorOk) return;

  HTTPClient http;
  http.begin(CLOUD_ENDPOINT_URL);
  http.addHeader("Content-Type", "application/json");

  String payload = "{\"temperatura\":" + String(tempC) +
                   ",\"humedad_aire\":" + String(humPct) +
                   ",\"humedad_suelo\":" + String(soilPct) +
                   ",\"ventilador\":" + String(fanState) +
                   ",\"riego\":" + String(waterState) + "}";

  http.POST(payload);
  http.end();
}

void handleUdpDiscovery() {
  int packetSize = udp.parsePacket();
  if (packetSize > 0) {
    char incoming[32];
    int len = udp.read(incoming, sizeof(incoming) - 1);
    if (len > 0) {
      incoming[len] = '\0';
      String msg = String(incoming);
      msg.trim();
      if (msg == "DISCOVER_ESP32") {
        udp.beginPacket(udp.remoteIP(), udp.remotePort());
        udp.print("ESP32_IOT_OK");
        udp.endPacket();
      }
    }
  }
}

void handleRoot() {
  server.send(200, "application/json", "{\"servicio\":\"ESP32_IoT_Bridge\",\"status\":\"OK\"}");
}

void handleEstado() {
  bool online = (millis() - lastFrameMs < 6000) && sensorOk;
  String json = "{\"temp\":" + String(tempC) +
                ",\"hum\":" + String(humPct) +
                ",\"soil\":" + String(soilPct) +
                ",\"fan\":" + String(fanState) +
                ",\"water\":" + String(waterState) +
                ",\"online\":" + String(online ? "true" : "false") + "}";
  server.send(200, "application/json", json);
}

void handleCmd() {
  if (server.hasArg("c")) {
    String cmd = server.arg("c");
    cmd.trim();
    if (cmd == "FAN:1" || cmd == "FAN:0" || cmd == "WATER:1" || cmd == "WATER:0" || cmd == "AUTO:1") {
      sendCommandToArduino(cmd);
      server.send(200, "application/json", "{\"status\":\"OK\",\"cmd\":\"" + cmd + "\"}");
      return;
    }
  }
  server.send(400, "application/json", "{\"status\":\"ERROR\"}");
}

void setup() {
  Serial.begin(115200);
  Serial2.begin(ESP_BAUD, SERIAL_8N1, ESP32_RX2_PIN, ESP32_TX2_PIN);

  WiFi.disconnect(true);
  delay(200);
  WiFi.mode(WIFI_AP);
  // Canal 1, red visible (0), máximo 4 dispositivos conectados
  bool apIniciado = WiFi.softAP(AP_SSID, AP_PASS, 1, 0, 4);

  Serial.println();
  if (apIniciado) {
    Serial.print("Red Wi-Fi visible creada: ");
    Serial.println(AP_SSID);
    Serial.print("IP local ESP32: ");
    Serial.println(WiFi.softAPIP());
  } else {
    Serial.println("[ERROR] No se pudo crear el AP. Revisa que AP_PASS tenga 8+ caracteres.");
  }

  MDNS.begin("esp32-iot");
  udp.begin(DISCOVERY_PORT);

  Serial.println("Listo para descubrir desde la App Android.");

  server.on("/", handleRoot);
  server.on("/api/estado", handleEstado);
  server.on("/api/cmd", handleCmd);
  server.begin();
}

void loop() {
  handleUdpDiscovery();
  server.handleClient();

  while (Serial2.available()) {
    String line = Serial2.readStringUntil('\n');
    Serial.println("[Arduino] " + line);
    parseArduinoFrame(line);
  }

  if (ENABLE_CLOUD_POST && (millis() - lastCloudPostMs >= 10000UL)) {
    lastCloudPostMs = millis();
    enviarNubeHTTP();
  }
}

#else
// =========================================================================
// IMPLEMENTACIÓN PARA ARDUINO UNO (SENSORES + LCD + RELÉS + SERVOMOTOR)
// =========================================================================
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <SoftwareSerial.h>
#include <Servo.h>

#define PIN_SERVO_WATER 12
#define SERVO_CERRADO   0
#define SERVO_ABIERTO   90

LiquidCrystal_I2C lcd(LCD_ADDR, LCD_COLS, LCD_ROWS);
DHT dht(PIN_DHT, DHT11);
SoftwareSerial btSerial(PIN_BT_RX, PIN_BT_TX);
SoftwareSerial espSerial(PIN_ESP_RX, PIN_ESP_TX); // ESP32 en A1 (RX) y A2 (TX)
Servo bombaServo;

unsigned long lastDhtReadMs = 0;
unsigned long servoMoveStartMs = 0;
bool servoMoving = false;
int lastServoTarget = -1;

bool autoMode = false;
bool fanState = false;
bool waterState = false;

void setAllLedsOff() {
  digitalWrite(PIN_LED_GREEN, LOW);
  digitalWrite(PIN_LED_YELLOW, LOW);
  digitalWrite(PIN_LED_RED, LOW);
}

void updateServoPosition(bool openWater) {
  int targetAngle = openWater ? SERVO_ABIERTO : SERVO_CERRADO;
  if (targetAngle == lastServoTarget) return; // Evita repetir movimiento si ya está en su posición

  lastServoTarget = targetAngle;
  if (!bombaServo.attached()) {
    bombaServo.attach(PIN_SERVO_WATER);
  }
  bombaServo.write(targetAngle);
  servoMoveStartMs = millis();
  servoMoving = true;
}

void handleServoIdle() {
  // Desacopla la señal PWM 600 ms después de girar para evitar tics por SoftwareSerial
  if (servoMoving && (millis() - servoMoveStartMs >= 600)) {
    if (bombaServo.attached()) {
      bombaServo.detach();
    }
    servoMoving = false;
  }
}

void updateRelays() {
  digitalWrite(PIN_RELAY_FAN, fanState ? LOW : HIGH);
  digitalWrite(PIN_RELAY_WATER, waterState ? LOW : HIGH);
  updateServoPosition(waterState);
}

void updateHeatLeds(int tempC) {
  setAllLedsOff();

  if (tempC <= TEMP_LOW_MAX_C) {
    digitalWrite(PIN_LED_GREEN, HIGH);
    Serial.println(F("Estado LED: VERDE (Temperatura Normal)"));
  } else if (tempC <= TEMP_MEDIUM_MAX_C) {
    digitalWrite(PIN_LED_YELLOW, HIGH);
    Serial.println(F("Estado LED: AMARILLO (Temperatura Media)"));
  } else {
    digitalWrite(PIN_LED_RED, HIGH);
    Serial.println(F("Estado LED: ROJO (Temperatura Alta)"));
  }
}

void showReadError() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(F("Error DHT11"));
  lcd.setCursor(0, 1);
  lcd.print(F("Revise sensor"));
  setAllLedsOff();

  Serial.println(F("[ERROR] No se pudo leer el sensor DHT11."));
  espSerial.println(F("ERR:DHT11"));
}

void showValues(int tempC, int humPct, int soilPct) {
  char line1[17];
  char line2[17];

  snprintf(line1, sizeof(line1), "T:%2dC  Suelo:%2d%%", tempC, soilPct);
  snprintf(line2, sizeof(line2), "H:%2d%% V:%d R:%d %c",
           humPct,
           fanState ? 1 : 0,
           waterState ? 1 : 0,
           autoMode ? 'A' : 'M');

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1);
  lcd.setCursor(0, 1);
  lcd.print(line2);

  Serial.print(F("Lectura -> "));
  Serial.print(line1);
  Serial.print(F(" | "));
  Serial.println(line2);

  String trama = "T:" + String(tempC) +
                 ",H:" + String(humPct) +
                 ",S:" + String(soilPct) +
                 ",F:" + String(fanState ? 1 : 0) +
                 ",W:" + String(waterState ? 1 : 0);
  espSerial.println(trama);
}

void parseCommandString(String cmd) {
  cmd.trim();
  if (cmd.length() == 0) return;
  cmd.toUpperCase();

  if (cmd == "AUTO:1" || cmd == "AUTO") {
    autoMode = true;
    Serial.println(F(">>> [OK] Modo AUTOMATICO activado."));
  } else if (cmd == "FAN:1" || cmd == "FAN ON" || cmd == "V:1" || cmd == "1") {
    autoMode = false;
    fanState = true;
    Serial.println(F(">>> [OK] Ventilador ENCENDIDO (Rele CH1 / D8 activo)."));
  } else if (cmd == "FAN:0" || cmd == "FAN OFF" || cmd == "V:0" || cmd == "0") {
    autoMode = false;
    fanState = false;
    Serial.println(F(">>> [OK] Ventilador APAGADO (Rele CH1 / D8 inactivo)."));
  } else if (cmd == "WATER:1" || cmd == "WATER ON" || cmd == "R:1") {
    autoMode = false;
    waterState = true;
    Serial.println(F(">>> [OK] Bomba de agua ABIERTA (Rele CH2 / D9 + Servo 90°)."));
  } else if (cmd == "WATER:0" || cmd == "WATER OFF" || cmd == "R:0") {
    autoMode = false;
    waterState = false;
    Serial.println(F(">>> [OK] Bomba de agua CERRADA (Rele CH2 / D9 + Servo 0°)."));
  } else {
    Serial.print(F(">>> [AVISO] Comando no reconocido: "));
    Serial.println(cmd);
    return;
  }

  updateRelays();
}

void checkCommands() {
  if (espSerial.available()) {
    parseCommandString(espSerial.readStringUntil('\n'));
  }
  if (Serial.available()) {
    parseCommandString(Serial.readStringUntil('\n'));
  }
}

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  Serial.setTimeout(50);

  Serial.println(F("===================================="));
  Serial.println(F("Sistema de Monitoreo IoT Iniciado"));
  Serial.println(F("Comandos Monitor Serie (9600 baud):"));
  Serial.println(F("  1  o  FAN:1   -> Encender ventilador"));
  Serial.println(F("  0  o  FAN:0   -> Apagar ventilador"));
  Serial.println(F("  WATER:1 / 0   -> Abrir / Cerrar bomba"));
  Serial.println(F("===================================="));

  espSerial.begin(ESP_BAUD);
  espSerial.setTimeout(50);
  espSerial.listen();

  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_LED_YELLOW, OUTPUT);
  pinMode(PIN_LED_RED, OUTPUT);
  setAllLedsOff();

  pinMode(PIN_RELAY_FAN, OUTPUT);
  pinMode(PIN_RELAY_WATER, OUTPUT);
  pinMode(PIN_RELAY_CH3, OUTPUT);
  pinMode(PIN_RELAY_CH4, OUTPUT);
  digitalWrite(PIN_RELAY_CH3, HIGH);
  digitalWrite(PIN_RELAY_CH4, HIGH);

  updateRelays();

  Wire.begin();
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(F("Iniciando..."));

  dht.begin();
}

void loop() {
  checkCommands();
  handleServoIdle();

  const unsigned long now = millis();
  if (now - lastDhtReadMs < DHT_READ_INTERVAL_MS) {
    return;
  }
  lastDhtReadMs = now;

  float humidity = dht.readHumidity();
  float temperature = dht.readTemperature();

  if (isnan(humidity) || isnan(temperature)) {
    showReadError();
    return;
  }

  int tempInt = (int)temperature;
  int humInt = (int)humidity;

  int rawSoil = analogRead(PIN_SOIL_SENSOR);
  int soilPct = constrain(map(rawSoil, SOIL_DRY_VALUE, SOIL_WET_VALUE, 0, 100), 0, 100);

  if (autoMode) {
    fanState = (tempInt > TEMP_FAN_ON_C);
    waterState = (soilPct < SOIL_WATER_ON_PCT);
    updateRelays();
  }

  showValues(tempInt, humInt, soilPct);
  updateHeatLeds(tempInt);
}
#endif