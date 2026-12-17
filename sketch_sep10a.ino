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
const char* AP_SSID = WIFI_SSID;
const char* AP_PASS = WIFI_PASSWORD;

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
    if (cmd == "FAN:1" || cmd == "FAN:0" || cmd == "WATER:1" || cmd == "WATER:0" ||
        cmd == "AUTO:1" || cmd == "IDLE_AUTO:30") {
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
// IMPLEMENTACIÓN PARA ARDUINO UNO (AUTÓNOMO + BT + BOMBA 12V + SERVO)
// =========================================================================
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <SoftwareSerial.h>
#include <Servo.h>

static const unsigned long INACTIVIDAD_MS   = (10UL * 60UL * 1000UL); // 10 min sin comandos manuales
static const unsigned long DURACION_AUTO_MS = (30UL * 60UL * 1000UL); // 30 min de vigilancia automática

LiquidCrystal_I2C lcd(LCD_ADDR, LCD_COLS, LCD_ROWS);
DHT dht(PIN_DHT, DHT11);
SoftwareSerial btSerial(PIN_BT_RX, PIN_BT_TX);    // HC-05/HC-06 en D6 (RX) y D7 (TX)
SoftwareSerial espSerial(PIN_ESP_RX, PIN_ESP_TX); // ESP32 en A1 (RX) y A2 (TX)
Servo bombaServo;

unsigned long lastDhtReadMs = 0;
unsigned long servoMoveStartMs = 0;
unsigned long lastManualCmdMs = 0;
unsigned long autoUntilMs = 0;
unsigned long lastListenSwitchMs = 0;
bool listeningEsp = true;
bool servoMoving = false;
int lastServoTarget = -1;

// Inicia en modo automático para actuar solo desde el arranque o tras desconexión total
bool autoMode = true;
bool fanState = false;
bool waterState = false;

void setAllLedsOff() {
  digitalWrite(PIN_LED_GREEN, LOW);
  digitalWrite(PIN_LED_YELLOW, LOW);
  digitalWrite(PIN_LED_RED, LOW);
}

void updateServoPosition(bool openWater) {
  int targetAngle = openWater ? SERVO_ABIERTO : SERVO_CERRADO;
  if (targetAngle == lastServoTarget) return;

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
  // CH1 (D8): Ventilador
  digitalWrite(PIN_RELAY_FAN, fanState ? LOW : HIGH);
  // CH2 (D9): Bomba de agua Brushless DC 12V (1238B) + Servomotor (D12) en paralelo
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
  btSerial.println(F("ERR:DHT11"));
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
  btSerial.println(trama);
}

void aplicarUmbralesAutomaticos(int tempInt, int soilPct) {
  // Umbral crítico de temperatura definido en Config.h (TEMP_FAN_ON_C = 27)
  fanState = (tempInt > TEMP_FAN_ON_C);
  // Umbral crítico de humedad del suelo definido en Config.h (SOIL_WATER_ON_PCT)
  waterState = (soilPct <= SOIL_WATER_ON_PCT);
  updateRelays();
}

void revisarInactividadYModoAuto(int tempInt, int soilPct) {
  unsigned long ahora = millis();

  // Si pasaron 10 min sin comando manual, activa modo automático por 30 min
  if (!autoMode && (ahora - lastManualCmdMs >= INACTIVIDAD_MS)) {
    autoMode = true;
    autoUntilMs = ahora + DURACION_AUTO_MS;
    Serial.println(F(">>> [AUTO] 10 min sin actividad: modo automatico activo por 30 min."));
  }

  // Si el modo automático por inactividad venció tras 30 min, vuelve a manual
  if (autoMode && autoUntilMs > 0 && (long)(ahora - autoUntilMs) >= 0) {
    autoMode = false;
    autoUntilMs = 0;
    lastManualCmdMs = ahora;
    Serial.println(F(">>> [AUTO] Ventana de 30 min finalizada; vuelve a modo manual."));
    return;
  }

  if (autoMode) {
    aplicarUmbralesAutomaticos(tempInt, soilPct);
  }
}

void parseCommandString(String cmd) {
  cmd.trim();
  if (cmd.length() == 0) return;
  cmd.toUpperCase();

  if (cmd == "IDLE_AUTO:30") {
    autoMode = true;
    autoUntilMs = millis() + DURACION_AUTO_MS;
    Serial.println(F(">>> [OK] Modo automatico por inactividad activado por 30 minutos."));
    return;
  }

  if (cmd == "AUTO:1" || cmd == "AUTO") {
    autoMode = true;
    autoUntilMs = millis() + DURACION_AUTO_MS;
    Serial.println(F(">>> [OK] Modo AUTOMATICO activado (30 min)."));
    return;
  }

  if (cmd == "FAN:1" || cmd == "FAN ON" || cmd == "V:1" || cmd == "1") {
    autoMode = false;
    autoUntilMs = 0;
    lastManualCmdMs = millis();
    fanState = true;
    Serial.println(F(">>> [OK] Ventilador ENCENDIDO (Rele CH1 / D8 activo)."));
  } else if (cmd == "FAN:0" || cmd == "FAN OFF" || cmd == "V:0" || cmd == "0") {
    autoMode = false;
    autoUntilMs = 0;
    lastManualCmdMs = millis();
    fanState = false;
    Serial.println(F(">>> [OK] Ventilador APAGADO (Rele CH1 / D8 inactivo)."));
  } else if (cmd == "WATER:1" || cmd == "WATER ON" || cmd == "R:1") {
    autoMode = false;
    autoUntilMs = 0;
    lastManualCmdMs = millis();
    waterState = true;
    Serial.println(F(">>> [OK] Bomba 12V ENCENDIDA (Rele CH2 / D9 activo + Servo 90°)."));
  } else if (cmd == "WATER:0" || cmd == "WATER OFF" || cmd == "R:0") {
    autoMode = false;
    autoUntilMs = 0;
    lastManualCmdMs = millis();
    waterState = false;
    Serial.println(F(">>> [OK] Bomba 12V APAGADA (Rele CH2 / D9 inactivo + Servo 0°)."));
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
  if (btSerial.available()) {
    parseCommandString(btSerial.readStringUntil('\n'));
  }
  if (Serial.available()) {
    parseCommandString(Serial.readStringUntil('\n'));
  }

  // Alterna escucha cada 500 ms entre ESP32 y HC-05/HC-06
  unsigned long now = millis();
  if (now - lastListenSwitchMs >= 500UL) {
    lastListenSwitchMs = now;
    listeningEsp = !listeningEsp;
    if (listeningEsp) {
      espSerial.listen();
    } else {
      btSerial.listen();
    }
  }
}

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  Serial.setTimeout(50);

  Serial.println(F("===================================="));
  Serial.println(F("Sistema de Monitoreo IoT Iniciado"));
  Serial.print(F("Umbral critico ventilador: > "));
  Serial.print(TEMP_FAN_ON_C);
  Serial.println(F(" C"));
  Serial.println(F("Bomba 12V (CH2/D9) + Servo (D12)"));
  Serial.println(F("Auto 30 min tras 10 min sin accion"));
  Serial.println(F("===================================="));

  espSerial.begin(ESP_BAUD);
  espSerial.setTimeout(50);

  btSerial.begin(BT_BAUD);
  btSerial.setTimeout(50);

  // Deja escuchando primero al ESP32 (canal principal)
  espSerial.listen();

  lastManualCmdMs = millis();
  autoUntilMs = millis() + DURACION_AUTO_MS;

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

  revisarInactividadYModoAuto(tempInt, soilPct);

  showValues(tempInt, humInt, soilPct);
  updateHeatLeds(tempInt);
}
#endif