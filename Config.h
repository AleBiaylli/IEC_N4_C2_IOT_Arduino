#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// =========================================================================
// UMBRALES COMPARTIDOS POR TODO EL SISTEMA (ARDUINO UNO + ESP32)
// =========================================================================
static const int TEMP_LOW_MAX_C = 24;      // <= 24 °C: Verde (Normal)
static const int TEMP_MEDIUM_MAX_C = 28;   // <= 28 °C: Amarillo | > 28 °C: Rojo (Alerta)
static const int TEMP_FAN_ON_C = 27;       // > 27 °C: Umbral crítico automático ventilador
static const int SOIL_WATER_ON_PCT = 15;   // <= 15 %: Umbral crítico automático bomba/servo
static const int SOIL_LOW_ALERT_PCT = 15;  // <= 15 %: Alerta suelo seco en App

static const unsigned long SERIAL_BAUD_RATE = 9600UL;
static const unsigned long ESP_BAUD = 9600UL;

#if defined(ESP32)
// =========================================================================
// CONFIGURACIÓN ESPECÍFICA DEL ESP32-WROOM-32 (WI-FI Y UART2)
// =========================================================================
static const char* WIFI_SSID = "IOTCONEXION";
static const char* WIFI_PASSWORD = "biaylli2026";

// Opcional: envío HTTP POST a servidor externo
static const bool ENABLE_CLOUD_POST = false;
static const char* CLOUD_ENDPOINT_URL = "http://tu-servidor.com/api/lecturas";

// Pines UART2 del ESP32 conectados al Arduino Uno (A1 y A2)
static const uint8_t ESP32_RX2_PIN = 16;   // Conectar a A2 del Arduino (con divisor 1k + 2k)
static const uint8_t ESP32_TX2_PIN = 17;   // Conectar directo a A1 del Arduino

#else
// =========================================================================
// CONFIGURACIÓN ESPECÍFICA DEL ARDUINO UNO (PIN-MAP COMPLETO)
// =========================================================================
static const uint8_t PIN_DHT = 2;
static const uint8_t PIN_LED_GREEN = 3;
static const uint8_t PIN_LED_YELLOW = 4;
static const uint8_t PIN_LED_RED = 5;

// Bluetooth HC-05/HC-06 con SoftwareSerial
static const uint8_t PIN_BT_RX = 6;        // RX Arduino (D6) <- TX módulo
static const uint8_t PIN_BT_TX = 7;        // TX Arduino (D7) -> RX módulo (con divisor 1k + 2k)
static const unsigned long BT_BAUD = 9600UL;
static const unsigned long BT_BAUD_RATE = 9600UL;

// Relé de 4 canales (activos en LOW)
static const uint8_t PIN_RELAY_FAN = 8;    // CH1 -> Ventilador
static const uint8_t PIN_RELAY_WATER = 9;  // CH2 -> Bomba de agua Brushless DC 12V (1238B)
static const uint8_t PIN_RELAY_CH3 = 10;   // CH3 -> Reserva
static const uint8_t PIN_RELAY_CH4 = 11;   // CH4 -> Reserva

// Servomotor bomba/válvula de agua (pin D12)
static const uint8_t PIN_SERVO_WATER = 12;
static const int SERVO_CERRADO = 0;
static const int SERVO_ABIERTO = 90;

// Sensor de Humedad del Suelo
static const uint8_t PIN_SOIL_SENSOR = A0;
static const int SOIL_DRY_VALUE = 1023;    // Lectura en seco (0%)
static const int SOIL_WET_VALUE = 300;     // Lectura en húmedo (100%)

// Comunicación serie hacia el ESP32-WROOM-32
static const uint8_t PIN_ESP_RX = A1;      // RX Arduino (A1) <- TX2 ESP32 (GPIO 17)
static const uint8_t PIN_ESP_TX = A2;      // TX Arduino (A2) -> RX2 ESP32 (GPIO 16)

// LCD I2C
static const uint8_t LCD_ADDR = 0x27;
static const uint8_t LCD_COLS = 16;
static const uint8_t LCD_ROWS = 2;

// Intervalo de lectura DHT11 (mínimo 2000 ms)
static const unsigned long DHT_READ_INTERVAL_MS = 2000UL;
#endif

#endif