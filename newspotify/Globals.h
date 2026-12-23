#pragma once
#include <Arduino.h>
#include <Arduino_GFX_Library.h>

// Set to 1 for offline UI/hardware testing without Wi-Fi or Relay; set to 0 for live mode
#ifndef DUMMY_TEST_MODE
#define DUMMY_TEST_MODE 0
#endif

// Name of the ESP32 setup hotspot.
#ifndef WIFI_SETUP_SSID
#define WIFI_SETUP_SSID "ESP32-Spotify"
#endif

// Password for the ESP32 setup hotspot; WPA2 passwords must be 8-63 characters.
#ifndef WIFI_SETUP_PASSWORD
#define WIFI_SETUP_PASSWORD "wifipassword"
#endif

class RoundUI;

// ==========================================
// DISPLAY & PINS (ESP32-C3 Super Mini + GC9B72)
// ==========================================
extern Arduino_GFX *gfx;
extern RoundUI ui;

// GC9B72 4-Wire SPI Pins (ESP32-C3 Safe GPIOs)
#define TFT_SCLK 4
#define TFT_MOSI 6
#define TFT_CS   7
#define TFT_DC   5
#define TFT_RST  10
#define TFT_BL   3

// KY-040 Rotary Encoder Pins (ESP32-C3 Safe GPIOs)
#ifndef ENC_CLK
#define ENC_CLK 0
#endif
#ifndef ENC_DT
#define ENC_DT 1
#endif
#ifndef ENC_SW
#define ENC_SW 20
#endif

// ALS-PT19 light sensor. GPIO 2 is the only free pin with a usable ADC.
#define ALS_PIN 2

// AHT30 temperature sensor (I2C). The bus pull-ups keep these strapping pins
// high at boot, as the ESP32-C3 needs.
#define I2C_SDA 8
#define I2C_SCL 9

// Set ENC_DIR_SIGN to 1 if this encoder's physical direction is inverted.
#ifndef ENC_DIR_SIGN
#define ENC_DIR_SIGN -1
#endif
// Use 4 for full-step KY-040 encoders or 2 for half-step variants.
#ifndef ENC_STEPS_PER_DETENT
#define ENC_STEPS_PER_DETENT 4
#endif

// ==========================================
// SPOTIFY CONFIGURATION (RELAY FLOW)
// ==========================================
extern const char *relay_base_url;
extern char device_id[32]; // Generated from MAC

// The tokens we receive from Relay
extern char spotify_refresh_token[512];
extern char spotify_access_token[512];

// ==========================================
// PLAYBACK STATE
// ==========================================
extern String currentArtist;
extern String currentSong;
extern String currentAlbumId;
extern String lastAlbumId;
extern String currentCoverUrl;
extern int currentDuration; // in milliseconds
extern int currentProgress; // in milliseconds
extern bool isPlaying;

// Max retries for Spotify API polls and unconfirmed commands.
#define SPOTIFY_MAX_RETRIES 5

// Interpolation / Dead Reckoning
extern unsigned long lastServerUpdateMillis; // Time when we received data
extern long lastServerProgress;              // Value received from server
extern int spotifyApiLastStatus;
extern uint32_t spotifyApiLastLatencyMs;
extern bool spotifyApiHasResult;
extern uint8_t spotifyApiRetryCount;
extern bool spotifyApiPersistentError;
extern bool spotifyTxPowerWasRaised;
extern bool spotifyCommandVerificationPending;
extern uint8_t spotifyCommandRetryCount;
extern bool spotifyCommandPersistentError;
extern String currentTrackId;

// ==========================================
// SYSTEM STATE
// ==========================================
extern bool shouldSaveConfig;
extern unsigned long lastInputTime;

// Volume Mode State
extern bool volumeModeActive;
extern int currentVolume; // Percent; -1 while unknown or not controllable
// Volume change per encoder detent, in percent.
#define VOLUME_STEP 5

// Configurable Settings
extern int screensaverTimeout;
extern int currentBrightness;
extern bool autoBrightness; // Backlight follows the ALS-PT19

// Backlight range in Auto. The maximum is the safe default for the 3.3V LDO.
#define AUTO_BRIGHTNESS_MIN 20
#define AUTO_BRIGHTNESS_MAX 115
// Sensor output in full darkness, in millivolts. Measured at about 1670 on the
// reference build; expect a value near 0 on boards that do not bias GPIO 2.
#ifndef ALS_OFFSET_MV
#define ALS_OFFSET_MV 1670
#endif
// Millivolts above the offset that map to the minimum and maximum level.
#ifndef ALS_DARK_MV
#define ALS_DARK_MV 10
#endif
#ifndef ALS_BRIGHT_MV
#define ALS_BRIGHT_MV 330
#endif

// Added to the AHT30 reading, to correct for heat from the board itself.
#ifndef TEMP_OFFSET_C
#define TEMP_OFFSET_C 0.0f
#endif

// Menu State
extern int menuIndex;
extern int menuLen;
extern const char *menuItems[];
// Factory reset confirmation: true when "Reset" is highlighted, not "Cancel".
extern bool factoryResetSelected;

// UI Modes
enum AppMode {
  MODE_CLOCK,
  MODE_PLAYING,
  MODE_MENU,
  MODE_INFO,
  MODE_CONFIG,
  MODE_NETWORK_STATUS,
  MODE_SPOTIFY_STATUS,
  MODE_CONFIRM_RESET
};
extern AppMode currentMode;

// Inputs
void setupInputs();
void handleInputs();
// True while a click may still become a double-click or long press. Blocking
// network calls should wait, because the button is polled from loop().
bool isButtonGesturePending();
