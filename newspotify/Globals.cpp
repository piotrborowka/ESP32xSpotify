#include "Globals.h"

// Spotify Config
const char *relay_base_url = "https://relay.example.com";
char device_id[32] = "";

char spotify_refresh_token[512] = "";
char spotify_access_token[512] = "";

// Playback State
String currentArtist = "Spotify";
String currentSong = "Waiting...";
String currentAlbumId = "";
String lastAlbumId = "";
String currentCoverUrl = "";
int currentDuration = 0;
int currentProgress = 0;
bool isPlaying = false;

// Interpolation
unsigned long lastServerUpdateMillis = 0;
long lastServerProgress = -1;
int spotifyApiLastStatus = 0;
uint32_t spotifyApiLastLatencyMs = 0;
bool spotifyApiHasResult = false;
uint8_t spotifyApiRetryCount = 0;
bool spotifyApiPersistentError = false;
bool spotifyTxPowerWasRaised = false;
bool spotifyCommandVerificationPending = false;
uint8_t spotifyCommandRetryCount = 0;
bool spotifyCommandPersistentError = false;
String currentTrackId = "";

// System
bool shouldSaveConfig = false;
AppMode currentMode = MODE_PLAYING;

// Volume Mode State
bool volumeModeActive = false;
int currentVolume = 50; // Default 50%

// Settings Defaults
int screensaverTimeout = 15000; // 15s default
int currentBrightness = 115;    // Safe default for ESP32-C3 3.3V LDO thermal headroom
unsigned long lastInputTime = 0;

// Menu Definition
const char *menuItems[] = {"Brightness", "Screensaver", "TX Power", "Info",
                           "Wi-Fi / NTP", "Spotify API", "Reboot",
                           "Factory Reset", "Exit"};
int menuLen = 9;
int menuIndex = 0;
bool factoryResetSelected = false;
