#include "ConfigManager.h"
#include "EncoderHandler.h"
#include "Globals.h"
#include "RoundUI.h"
#include "SensorManager.h"
#include "SpotifyManager.h"
#include "UIManager.h"
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <Arduino_GC9B72.h>

Arduino_DataBus *bus = new Arduino_ESP32SPI(TFT_DC, TFT_CS, TFT_SCLK, TFT_MOSI, GFX_NOT_DEFINED);
Arduino_GFX *gfx = new Arduino_GC9B72(bus, TFT_RST, 0 /*rotation*/, false /*IPS*/, 360, 360);
RoundUI ui;

void setup() {
  Serial.begin(115200);
  unsigned long serialWaitStart = millis();
  while (!Serial && millis() - serialWaitStart < 3000) {
    delay(10);
  }
  Serial.println("Starting ESP32-C3 Spotify Display...");

  // 1. Setup Display (GC9B72 360x360)
  setupUI();

  // 2. Setup Config (WiFi + Keys)
  setupConfig();

#if !DUMMY_TEST_MODE
  // Warsaw time with automatic Central European daylight-saving transitions.
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org",
               "time.nist.gov");
#endif

  // 3. Setup Inputs (KY-040 Encoder)
  EncoderHandler::begin();
  setupInputs();

  // 4. Setup Sensors (ALS-PT19 + AHT30)
  setupSensors();

  // 5. Setup Spotify (Auth)
  setupSpotify();

  Serial.println("Setup Complete.");
}

void loop() {
  // Input Handling
  handleInputs();

  // Power Saving / Screensaver
  if (currentMode == MODE_PLAYING && !isPlaying) {
    if (millis() - lastInputTime > (unsigned long)screensaverTimeout) {
      currentMode = MODE_CLOCK;
    }
  }

  // Wake on Play (Auto-Wake)
  if (currentMode == MODE_CLOCK && isPlaying) {
    currentMode = MODE_PLAYING;
    lastInputTime = millis();
  }

  // Auto brightness and temperature
  loopSensors();

  // UI Loop (dirty-region updates)
  loopUI();

  // Spotify Loop (Polled every few seconds)
  loopSpotify();

  // Save Config if Token Rotated
  if (shouldSaveConfig) {
    saveConfig();
    shouldSaveConfig = false;
  }
}
