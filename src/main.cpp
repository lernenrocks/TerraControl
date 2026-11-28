/*
 * WiFiManager Test - Minimal Setup
 * Zweiter ESP32 ohne angeschlossene Hardware
 * Komplett clean - nur WiFiManager
 */

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
#include "wifi_config.h"
#include "network/WiFiManager.h"
#include "sensors/SensorManager.h"
#include "sensors/SoilMoisture.h"
#include "sensors/SensorTypes.h" // @note remove if loading from JSON is implemented
#include "storage/NvsStorage.h"

#define APP_VERSION "0.1"

void setup()
{
  Serial.begin(115200);
  delay(2000); // Zeit zum Öffnen des Serial Monitors

  /** @note Boot Counter für Debugging */
  /*
  Preferences prefs;
  prefs.begin("system", false);
  uint32_t bootCount = prefs.getUInt("bootCount", 0);
  bootCount++;
  prefs.putUInt("bootCount", bootCount);
  prefs.end();
*/
  // esp_reset_reason_t rr = esp_reset_reason();
  // Serial.printf("\n=== BOOT START === (#%u, reset=%d)\n", bootCount, (int)rr);
  Serial.printf("Version: %s\n", APP_VERSION);
  Serial.printf("Freier Heap: %u Bytes\n", ESP.getFreeHeap());
  NvsStorage::init();

  Serial.println("\n--- Setup abgeschlossen ---");
  Serial.println("Bereit für WiFiManager Neuaufbau\n");
  if (!SensorManager::init())
  {
    Serial.println("nicht alle Sensoren initialisiert, Logs prüfen");
  }
  else
    Serial.println("Sensoren initialisiert");

  // Testaufruf: Kalibrierungs-JSON-Pfad für den Bodenfeuchtesensor durchspielen.
  // idx=8 gilt nur für den heutigen Boot (alle 8 DHT-Allokationen erfolgreich, Soil Moisture als 9. Sensor) - kein stabiler Wert.
  StaticJsonDocument<64> calDoc;
  calDoc[CALIBRATE_KEY_DRY] = 3080.0f;
  calDoc[CALIBRATE_KEY_WET] = 1220.0f;
  if (SensorManager::calibrateSensorHardware(calDoc.as<JsonObjectConst>(), 8))
    Serial.println("Soil Moisture kalibriert");
  else
    Serial.println("Soil Moisture Kalibrierung fehlgeschlagen");

  Serial.println("--- Sensor-Konfiguration ---");
  SensorManager::printSensorConfigsToSerial();

  Serial.println("Setup beendet.");
}

void loop()
{
  unsigned long now = millis();
// Controller::update(now);

  static unsigned long lastSensorPrint = 0;
  if (now - lastSensorPrint >= 5000)
  {
    lastSensorPrint = now;
    SensorManager::printSensorsToSerial(now);
  }
}
