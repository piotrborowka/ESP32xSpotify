#include "ConfigManager.h"
#include "Globals.h"
#include "RoundUI.h"
#include "UIManager.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>

#define FILESYSTEM LittleFS

static void loadConfig() {
  if (FILESYSTEM.begin(true)) {
    Serial.println("mounted file system");
    if (FILESYSTEM.exists("/config.json")) {
      Serial.println("reading config file");
      File configFile = FILESYSTEM.open("/config.json", "r");
      if (configFile) {
        JsonDocument json;
        DeserializationError error = deserializeJson(json, configFile);
        configFile.close();

        if (!error) {
          Serial.println("\nparsed json");
          if (!json["spotify_refresh_token"].isNull()) {
            strncpy(spotify_refresh_token, json["spotify_refresh_token"],
                    sizeof(spotify_refresh_token) - 1);
            spotify_refresh_token[sizeof(spotify_refresh_token) - 1] = 0;
          }
          if (!json["screensaverTimeout"].isNull())
            screensaverTimeout = json["screensaverTimeout"];
          if (!json["currentBrightness"].isNull())
            currentBrightness = json["currentBrightness"];
          autoBrightness = json["autoBrightness"] | false;
        } else {
          Serial.println("failed to load json config");
        }
      }
    }
  } else {
    Serial.println("failed to mount FS");
  }
}

void saveConfig() {
  Serial.println("saving config");
  JsonDocument json;
  json["spotify_refresh_token"] =
      (strcmp(spotify_refresh_token, "DUMMY_REFRESH_TOKEN") == 0)
          ? ""
          : spotify_refresh_token;
  json["screensaverTimeout"] = screensaverTimeout;
  json["currentBrightness"] = currentBrightness;
  json["autoBrightness"] = autoBrightness;

  File configFile = FILESYSTEM.open("/config.json", "w");
  if (!configFile) {
    Serial.println("failed to open config file for writing");
    return;
  }
  serializeJson(json, configFile);
  configFile.close();
}

void resetConfig() {
  Serial.println("!!! Factory Reset Initiated !!!");
  if (FILESYSTEM.begin(true)) {
    if (FILESYSTEM.exists("/config.json")) {
      FILESYSTEM.remove("/config.json");
      Serial.println("Config file deleted.");
    }
  }

  // Clear RAM
  memset(spotify_refresh_token, 0, sizeof(spotify_refresh_token));
  memset(spotify_access_token, 0, sizeof(spotify_access_token));

  // UI Feedback
  drawStatus("FACTORY RESET", "Please Wait...");

  // Erase saved Wi-Fi credentials so the setup hotspot opens after restart
  WiFiManager wifiManager;
  wifiManager.resetSettings();
  delay(1000);

  ESP.restart();
}

static void resetWifiSettings() {
  Serial.println("[WiFi] Clearing saved Wi-Fi credentials");
  drawStatus("RESETTING WI-FI", "Restarting...");

  WiFiManager wifiManager;
  wifiManager.resetSettings();

  delay(750);
  ESP.restart();
}

namespace {
unsigned long hotspotCheckAt = 0;
bool hotspotReadyShown = false;
volatile uint32_t hotspotProbeRequests = 0;
bool wifiCredentialsSaved = false;
int8_t activeWifiPowerLevel = -1;

struct WifiPowerLevel {
  wifi_power_t power;
  const char *label;
};

const WifiPowerLevel wifiPowerLevels[] = {
    {WIFI_POWER_11dBm, "11 dBm"},
    {WIFI_POWER_15dBm, "15 dBm"},
    {WIFI_POWER_19_5dBm, "19.5 dBm"},
};
const uint8_t wifiPowerLevelCount =
    sizeof(wifiPowerLevels) / sizeof(wifiPowerLevels[0]);
const uint32_t wifiConnectAttemptMs = 30000UL;
const uint8_t wifiConnectAttemptSeconds = 30;

void limitWifiTransmitPower() {
  if (WiFi.setTxPower(WIFI_POWER_8_5dBm)) {
    Serial.println("[WiFi] TX power limited to 8.5 dBm");
    activeWifiPowerLevel = -1;
  } else {
    Serial.println("[WiFi] Failed to limit TX power to 8.5 dBm");
  }
}

void checkWifiResetGesture() {
  static unsigned long buttonHeldSince = 0;
  const bool pressed = digitalRead(ENC_SW) == LOW;

  if (!pressed) {
    buttonHeldSince = 0;
    return;
  }

  if (buttonHeldSince == 0)
    buttonHeldSince = millis();

  if (millis() - buttonHeldSince >= 3000)
    resetWifiSettings();
}

bool connectConfiguredWifiWithPowerRamp() {
  if (WiFi.SSID().length() == 0) {
    Serial.println("[WiFi] No saved network credentials to try");
    return false;
  }

  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);

  for (uint8_t i = 0; i < wifiPowerLevelCount; ++i) {
    if (!WiFi.setTxPower(wifiPowerLevels[i].power)) {
      Serial.printf("[WiFi] Failed to set TX power to %s; aborting retries\n",
                    wifiPowerLevels[i].label);
      return false;
    }
    activeWifiPowerLevel = i;

    Serial.printf("[WiFi] Attempt %u/%u at %s\n", i + 1,
                  wifiPowerLevelCount, wifiPowerLevels[i].label);
    drawWifiConnectionProgress(i + 1, wifiPowerLevelCount,
                               wifiPowerLevels[i].label,
                               wifiConnectAttemptSeconds);
    wl_status_t beginStatus = WiFi.begin();
    if (beginStatus == WL_CONNECT_FAILED)
      Serial.printf("[WiFi] Attempt %u/%u failed to start\n", i + 1,
                    wifiPowerLevelCount);

    const unsigned long attemptStartedAt = millis();
    uint8_t lastRemainingSeconds = wifiConnectAttemptSeconds;
    while (WiFi.status() != WL_CONNECTED &&
           millis() - attemptStartedAt < wifiConnectAttemptMs) {
      checkWifiResetGesture();
      const unsigned long elapsed = millis() - attemptStartedAt;
      if (elapsed >= wifiConnectAttemptMs)
        break;
      const uint8_t remainingSeconds =
          (wifiConnectAttemptMs - elapsed + 999UL) / 1000UL;
      if (remainingSeconds != lastRemainingSeconds) {
        drawWifiConnectionProgress(i + 1, wifiPowerLevelCount,
                                   wifiPowerLevels[i].label,
                                   remainingSeconds);
        lastRemainingSeconds = remainingSeconds;
      }
      delay(100);
    }

    if (WiFi.status() == WL_CONNECTED) {
      WiFi.setAutoReconnect(true);
      Serial.printf("[WiFi] Connected at %s\n", wifiPowerLevels[i].label);
      return true;
    }

    Serial.printf("[WiFi] Attempt %u/%u timed out\n", i + 1,
                  wifiPowerLevelCount);
    WiFi.disconnect(false, false);
  }

  return false;
}

void verifyHotspotIsEnabled() {
  if (hotspotCheckAt == 0 || (long)(millis() - hotspotCheckAt) < 0)
    return;

  IPAddress apIp = WiFi.softAPIP();
  bool apModeEnabled = (WiFi.getMode() & WIFI_AP) != 0;
  String apSsid = WiFi.softAPSSID();
  bool apReady = apModeEnabled && apSsid == WIFI_SETUP_SSID && apIp[0] != 0;
  Serial.printf("[WiFi] Hotspot check: mode=%s, ssid=%s, ip=%s, clients=%u, probes=%lu\n",
                apModeEnabled ? "AP" : "off", apSsid.c_str(),
                apIp.toString().c_str(), WiFi.softAPgetStationNum(),
                (unsigned long)hotspotProbeRequests);

  if (!apReady) {
    hotspotReadyShown = false;
    drawWifiHotspotStatus("", false);
    Serial.println("[WiFi] Setup hotspot unavailable; restarting AP");
    WiFi.mode(WIFI_AP_STA);
    bool started = WiFi.softAP(WIFI_SETUP_SSID, WIFI_SETUP_PASSWORD);
    Serial.printf("[WiFi] Setup hotspot recovery %s\n",
                  started ? "succeeded" : "failed");
    if (started)
      limitWifiTransmitPower();
  } else if (!hotspotReadyShown) {
    drawWifiHotspotStatus(apIp.toString(), true);
    hotspotReadyShown = true;
  }

  hotspotCheckAt = millis() + (apReady ? 5000 : 3000);
}
} // namespace

bool increaseWifiTransmitPower() {
  const uint8_t nextLevel =
      activeWifiPowerLevel < 0 ? 0 : (uint8_t)(activeWifiPowerLevel + 1);
  if (nextLevel >= wifiPowerLevelCount) {
    Serial.println("[WiFi] TX power is already at the maximum connection level");
    return false;
  }

  if (!WiFi.setTxPower(wifiPowerLevels[nextLevel].power)) {
    Serial.printf("[WiFi] Failed to raise TX power to %s\n",
                  wifiPowerLevels[nextLevel].label);
    return false;
  }

  activeWifiPowerLevel = nextLevel;
  Serial.printf("[WiFi] TX power raised to %s\n",
                wifiPowerLevels[activeWifiPowerLevel].label);
  return true;
}

const char *getWifiTransmitPowerLabel() {
  if (activeWifiPowerLevel < 0)
    return "Unknown";
  return wifiPowerLevels[activeWifiPowerLevel].label;
}

static void pollRelayForToken() {
  String pollUrl =
      String(relay_base_url) + "/poll.php?device_id=" + String(device_id);
  String loginUrl =
      String(relay_base_url) + "/login.php?device_id=" + String(device_id);
  unsigned long lastWaitingLogAt = 0;
  unsigned long lastInvalidJsonLogAt = 0;
  int lastPollError = 0;

  ui.drawQRCodeScreen(loginUrl.c_str(), "Hold button 3s: Reset Wi-Fi");
  Serial.printf("[Pairing] Polling relay for device %s\n", device_id);

  while (true) {
    checkWifiResetGesture();

    WiFiClientSecure secureClient;
    HTTPClient http;
    bool begun = false;
    if (pollUrl.startsWith("https://")) {
      secureClient.setInsecure();
      begun = http.begin(secureClient, pollUrl);
    } else {
      begun = http.begin(pollUrl);
    }

    if (begun) {
      http.setTimeout(5000);
      const char *responseHeaders[] = {"Content-Type"};
      http.collectHeaders(responseHeaders, 1);
      int httpCode = http.GET();
      if (httpCode == 200) {
        String response = http.getString();
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, response);

        if (error) {
          if (millis() - lastInvalidJsonLogAt >= 30000UL) {
            const uint8_t firstByte =
                response.length() ? (uint8_t)response.charAt(0) : 0;
            Serial.printf(
                "[Pairing] Invalid relay JSON: %s, HTTP %d, type=%s, "
                "bytes=%u, first=0x%02X\n",
                error.c_str(), httpCode, http.header("Content-Type").c_str(),
                (unsigned int)response.length(), firstByte);
            lastInvalidJsonLogAt = millis();
          }
        } else if (doc["refresh_token"].is<const char *>() &&
                   strlen(doc["refresh_token"].as<const char *>()) > 0) {
          const char *rt = doc["refresh_token"].as<const char *>();
          strncpy(spotify_refresh_token, rt, sizeof(spotify_refresh_token) - 1);
          spotify_refresh_token[sizeof(spotify_refresh_token) - 1] = 0;
          saveConfig();

          Serial.println("[Pairing] Refresh token received and saved");
          drawStatus("SUCCESS!", "Rebooting...");
          delay(2000);
          ESP.restart();
        } else {
          Serial.println("[Pairing] Relay returned HTTP 200 without a refresh token");
        }
        lastPollError = 0;
      } else if (httpCode == 202) {
        if (millis() - lastWaitingLogAt >= 30000UL) {
          Serial.println("[Pairing] Relay is still waiting for Spotify authorization");
          lastWaitingLogAt = millis();
        }
        lastPollError = 0;
      } else if (httpCode < 0) {
        if (httpCode != lastPollError) {
          Serial.printf("[Pairing] Relay request failed: %s (%d)\n",
                        HTTPClient::errorToString(httpCode).c_str(), httpCode);
          lastPollError = httpCode;
        }
      } else {
        if (httpCode != lastPollError) {
          Serial.printf("[Pairing] Relay returned HTTP %d\n", httpCode);
          lastPollError = httpCode;
        }
      }
      http.end();
    } else if (lastPollError != -1) {
      Serial.println("[Pairing] Failed to initialize relay poll request");
      lastPollError = -1;
    }

    for (uint8_t i = 0; i < 30; ++i) {
      checkWifiResetGesture();
      delay(100);
    }
  }
}

void setupConfig() {
  // 1. Generate Device ID from MAC Address
  uint64_t chipid = ESP.getEfuseMac();
  snprintf(device_id, 32, "%04X%08lX", (unsigned int)(chipid >> 32),
           (unsigned long)chipid);
  Serial.print("Device ID: ");
  Serial.println(device_id);

  loadConfig();

  // Apply loaded brightness immediately
  ui.setBrightness(currentBrightness);
  lastInputTime = millis();

#if DUMMY_TEST_MODE
  Serial.println("[DUMMY] Offline test mode enabled - skipping WiFi & Relay.");
  if (strlen(spotify_refresh_token) < 10) {
    strcpy(spotify_refresh_token, "DUMMY_REFRESH_TOKEN");
  }
  return;
#endif

  // 2. Connect WiFi
  WiFiManager wifiManager;
  wifiManager.setDebugOutput(true);
  wifiManager.setConfigPortalBlocking(false);
  wifiManager.setSaveConnect(false);
  wifiManager.setSaveConnectTimeout(1);
  wifiManager.setWiFiAPHidden(false);
  wifiManager.setWiFiAPChannel(1);
  wifiManager.setAPStaticIPConfig(IPAddress(192, 168, 4, 1),
                                  IPAddress(192, 168, 4, 1),
                                  IPAddress(255, 255, 255, 0));
  wifiManager.setSaveConfigCallback([]() {
    wifiCredentialsSaved = true;
    Serial.println("[WiFi] Credentials saved; starting power ramp");
  });
  WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
    if (event == ARDUINO_EVENT_WIFI_AP_PROBEREQRECVED) {
      hotspotProbeRequests = hotspotProbeRequests + 1;
    } else if (event == ARDUINO_EVENT_WIFI_AP_STACONNECTED) {
      Serial.printf("[WiFi] Client associated; aid=%u\n",
                    info.wifi_ap_staconnected.aid);
    } else if (event == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) {
      Serial.printf("[WiFi] Client disconnected; reason=%u\n",
                    info.wifi_ap_stadisconnected.reason);
    } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
      Serial.printf("[WiFi] Station disconnected; reason=%u\n",
                    info.wifi_sta_disconnected.reason);
    }
  });
  wifiManager.setAPCallback([](WiFiManager *) {
    limitWifiTransmitPower();
    IPAddress apIp = WiFi.softAPIP();
    hotspotReadyShown = false;
    drawWifiHotspotStatus(apIp.toString(), false);
    hotspotCheckAt = millis() + 3000;
  });
  Serial.printf("[WiFi] Starting WiFiManager; setup AP: %s\n",
                WIFI_SETUP_SSID);
  Serial.println("[WiFi] Trying 3 transmit-power levels for 30 seconds each");
  bool connected = false;
#if defined(FORCE_WIFI_PORTAL) && FORCE_WIFI_PORTAL
  WiFi.mode(WIFI_AP_STA);
  wifiManager.startConfigPortal(WIFI_SETUP_SSID, WIFI_SETUP_PASSWORD);
#else
  WiFi.mode(WIFI_STA);
  if (WiFi.SSID().length() > 0) {
    connected = connectConfiguredWifiWithPowerRamp();
  } else {
    Serial.println("[WiFi] No saved network; starting setup hotspot");
  }

  if (!connected) {
    WiFi.mode(WIFI_AP_STA);
    wifiManager.startConfigPortal(WIFI_SETUP_SSID, WIFI_SETUP_PASSWORD);
  }
#endif

  while (!connected && wifiManager.getConfigPortalActive()) {
    checkWifiResetGesture();
    verifyHotspotIsEnabled();
    connected = wifiManager.process();
    if (connected) {
      if (!wifiManager.stopConfigPortal())
        Serial.println("[WiFi] Setup portal shutdown reported failure");
    } else if (wifiCredentialsSaved) {
      wifiCredentialsSaved = false;
      connected = connectConfiguredWifiWithPowerRamp();
      if (connected) {
        if (!wifiManager.stopConfigPortal())
          Serial.println("[WiFi] Setup portal shutdown reported failure");
      } else {
        Serial.println("[WiFi] All power levels failed; keeping setup hotspot");
        WiFi.disconnect(false, false);
        WiFi.mode(WIFI_AP_STA);
        limitWifiTransmitPower();
        IPAddress apIp = WiFi.softAPIP();
        bool apReady = WiFi.softAPSSID() == WIFI_SETUP_SSID && apIp[0] != 0;
        drawWifiHotspotStatus(apIp.toString(), apReady);
        hotspotReadyShown = apReady;
        hotspotCheckAt = millis() + (apReady ? 5000 : 3000);
      }
    }
    delay(10);
  }

  if (!connected) {
    Serial.println("Failed to connect to WiFi. Restarting...");
    ESP.restart();
  }
  Serial.print("[WiFi] Connected. IP: ");
  Serial.println(WiFi.localIP());

  // 3. Check Protocol
  if (strlen(spotify_refresh_token) < 10) {
    // No Token -> Enter Pairing Mode
    pollRelayForToken();
  }

  Serial.println("Config Valid. Proceeding...");
}
