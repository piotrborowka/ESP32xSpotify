#include "UIManager.h"
#include "Globals.h"
#include "RoundUI.h"
#include "ConfigManager.h"
#include "SensorManager.h"
#include "qrcode.h"
#include <WiFi.h>
#include <time.h>

namespace {
AppMode lastRenderedMode = MODE_CONFIG;
int lastMenuIndex = -1;
bool lastFactoryResetSelected = false;
String lastMenuValue = "";
unsigned long lastClockFrame = 0;
unsigned long lastStatusFrame = 0;
unsigned long lastPlayingFrame = 0;
String lastNetworkStatusRows[5];
String lastSpotifyStatusRows[2];
uint8_t lastWifiConnectAttemptDisplayed = 0;

String escapeWifiQrField(const char *value) {
  String escaped;
  while (*value) {
    char ch = *value++;
    if (ch == '\\' || ch == ';' || ch == ',' || ch == ':' || ch == '"')
      escaped += '\\';
    escaped += ch;
  }
  return escaped;
}

#if DUMMY_TEST_MODE
String getBuildDate() {
  static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  int month = 1;
  for (int i = 0; i < 12; ++i) {
    if (strncmp(__DATE__, months[i], 3) == 0) {
      month = i + 1;
      break;
    }
  }

  char date[11];
  snprintf(date, sizeof(date), "%02d/%02d/%04d", atoi(__DATE__ + 4), month,
           atoi(__DATE__ + 7));
  return String(date);
}
#endif

String getCurrentMenuValue() {
  String label = String(menuItems[menuIndex]);
  if (label == "Brightness")
    return autoBrightness
               ? String("Auto")
               : String(map(currentBrightness, 0, 255, 0, 100)) + "%";
  if (label == "Screensaver")
    return String(screensaverTimeout / 1000) + "s";
  if (label == "TX Power")
    return getWifiTransmitPowerLabel();
  return "";
}

void drawStatusFrame(const char *title) {
  if (!gfx)
    return;

  gfx->fillScreen(COLOR_BG);
  gfx->drawCircle(180, 180, 168, COLOR_SPOTIFY_GREEN);
  gfx->setTextSize(2);
  gfx->setTextColor(COLOR_SPOTIFY_GREEN, COLOR_BG);
  gfx->setCursor(180 - (strlen(title) * 12) / 2, 58);
  gfx->print(title);

  gfx->setTextSize(1);
  gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
  gfx->setCursor(104, 280);
  gfx->print("Press button to return");
}

void drawStatusRow(int16_t y, const String &text, String &lastText,
                   bool forceRedraw) {
  if (!forceRedraw && text == lastText)
    return;

  lastText = text;
  gfx->fillRect(64, y - 2, 280, 14, COLOR_BG);
  gfx->setTextSize(1);
  gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
  gfx->setCursor(72, y);
  gfx->print(text);
}

void drawNetworkStatus(bool drawFrame) {
  if (!gfx)
    return;

  if (drawFrame)
    drawStatusFrame("WI-FI / NTP");

#if DUMMY_TEST_MODE
  drawStatusRow(112, "Wi-Fi: Disabled (dummy)", lastNetworkStatusRows[0],
                drawFrame);
  drawStatusRow(140, "IP: --", lastNetworkStatusRows[1], drawFrame);
  drawStatusRow(168, "Signal: --", lastNetworkStatusRows[2], drawFrame);
  drawStatusRow(196, "NTP: Disabled (dummy)", lastNetworkStatusRows[3],
                drawFrame);
#else
  const bool connected = WiFi.status() == WL_CONNECTED;
  String wifiStatus = "Wi-Fi: ";
  wifiStatus += connected ? "Connected" : "Disconnected";
  drawStatusRow(112, wifiStatus, lastNetworkStatusRows[0], drawFrame);

  String ssid = "SSID: ";
  ssid += connected ? WiFi.SSID() : String("--");
  drawStatusRow(140, ssid, lastNetworkStatusRows[1], drawFrame);

  String ip = "IP: ";
  ip += connected ? WiFi.localIP().toString() : String("--");
  drawStatusRow(168, ip, lastNetworkStatusRows[2], drawFrame);

  String signal = "Signal: ";
  if (connected) {
    signal += String(WiFi.RSSI()) + " dBm";
  } else {
    signal += "--";
  }
  drawStatusRow(196, signal, lastNetworkStatusRows[3], drawFrame);

  struct tm timeinfo;
  drawStatusRow(224, getLocalTime(&timeinfo, 0) ? "NTP: Synced"
                                                 : "NTP: Not synced",
                lastNetworkStatusRows[4], drawFrame);
#endif
}

void drawSpotifyApiStatus(bool drawFrame) {
  if (!gfx)
    return;

  if (drawFrame)
    drawStatusFrame("SPOTIFY API");

  String apiStatus;
  String latency;
#if DUMMY_TEST_MODE
  apiStatus = "API: Disabled (dummy mode)";
  latency = "Latency: --";
#else
  if (strlen(spotify_access_token) < 10) {
    apiStatus = "API: No access token";
    latency = "Latency: --";
  } else if (spotifyApiPersistentError) {
    apiStatus = "API Error (-1)";
    latency = spotifyTxPowerWasRaised ? "TX power raised" : "TX unchanged";
  } else if (spotifyCommandPersistentError) {
    apiStatus = "Command not confirmed";
    latency = "Check Spotify playback";
  } else if (spotifyCommandVerificationPending) {
    apiStatus = "Verifying command ";
    apiStatus += String(spotifyCommandRetryCount) + "/" +
                 String(SPOTIFY_MAX_RETRIES);
    latency = "Waiting for playback state";
  } else if (spotifyApiRetryCount > 0) {
    apiStatus = "Retrying API ";
    apiStatus += String(spotifyApiRetryCount) + "/" +
                 String(SPOTIFY_MAX_RETRIES);
    latency = "Latency: ";
    latency += String(spotifyApiLastLatencyMs) + " ms";
  } else if (!spotifyApiHasResult) {
    apiStatus = "API: Waiting for poll";
    latency = "Latency: --";
  } else {
    apiStatus = "API: ";
    if (spotifyApiLastStatus == 200)
      apiStatus += "OK (200)";
    else if (spotifyApiLastStatus == 204)
      apiStatus += "No playback (204)";
    else if (spotifyApiLastStatus > 0) {
      apiStatus += "HTTP ";
      apiStatus += String(spotifyApiLastStatus);
    } else {
      apiStatus += "No response";
    }
    latency = "Latency: ";
    latency += String(spotifyApiLastLatencyMs) + " ms";
  }
#endif
  drawStatusRow(126, apiStatus, lastSpotifyStatusRows[0], drawFrame);
  drawStatusRow(158, latency, lastSpotifyStatusRows[1], drawFrame);
}
} // namespace

void drawStatus(String line1, String line2) {
  if (!gfx)
    return;

  gfx->fillScreen(COLOR_BG);
  gfx->drawCircle(180, 180, 168, COLOR_SPOTIFY_GREEN);

  gfx->setTextSize(2);
  gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
  int16_t x1 = 180 - (line1.length() * 12) / 2;
  if (x1 < 24)
    x1 = 24;
  gfx->setCursor(x1, line2.length() ? 156 : 172);
  gfx->print(line1);

  if (line2.length() > 0) {
    gfx->setTextSize(1);
    gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
    int16_t x2 = 180 - (line2.length() * 6) / 2;
    if (x2 < 24)
      x2 = 24;
    gfx->setCursor(x2, 192);
    gfx->print(line2);
  }
}

void drawWifiConnectionProgress(uint8_t attempt, uint8_t total,
                                const char *txPower,
                                uint8_t secondsRemaining) {
  if (!gfx)
    return;

  lastRenderedMode = MODE_CONFIG;
  if (lastWifiConnectAttemptDisplayed != attempt) {
    gfx->fillScreen(COLOR_BG);
    gfx->drawCircle(180, 180, 168, COLOR_SPOTIFY_GREEN);

    gfx->setTextSize(2);
    gfx->setTextColor(COLOR_SPOTIFY_GREEN, COLOR_BG);
    gfx->setCursor(180 - (16 * 12) / 2, 78);
    gfx->print("CONNECTING WI-FI");

    String attemptLabel = "Attempt " + String(attempt) + "/" + String(total);
    gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
    gfx->setCursor(180 - (attemptLabel.length() * 12) / 2, 140);
    gfx->print(attemptLabel);

    String powerLabel = "TX Power: ";
    powerLabel += txPower;
    gfx->setTextSize(1);
    gfx->setCursor(180 - (powerLabel.length() * 3), 180);
    gfx->print(powerLabel);

    gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
    gfx->setCursor(94, 258);
    gfx->print("Hold button 3s: Reset Wi-Fi");
    lastWifiConnectAttemptDisplayed = attempt;
  }

  gfx->fillRect(60, 198, 240, 16, COLOR_BG);
  gfx->setTextSize(1);
  gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
  String countdownLabel = attempt < total ? "Next power in " : "Hotspot in ";
  countdownLabel += String(secondsRemaining);
  countdownLabel += "s";
  gfx->setCursor(180 - (countdownLabel.length() * 3), 200);
  gfx->print(countdownLabel);
}

void drawWifiHotspotStatus(const String &ip, bool ready) {
  if (!gfx)
    return;

  lastRenderedMode = MODE_CONFIG;
  lastWifiConnectAttemptDisplayed = 0;
  gfx->fillScreen(COLOR_BG);
  gfx->drawCircle(180, 180, 168, COLOR_SPOTIFY_GREEN);
  gfx->setTextSize(2);
  gfx->setTextColor(COLOR_SPOTIFY_GREEN, COLOR_BG);
  gfx->setCursor(102, 46);
  gfx->print(ready ? "HOTSPOT READY" : "HOTSPOT BOOT");

  if (ready) {
    String wifiQr = "WIFI:T:WPA;S:";
    wifiQr += escapeWifiQrField(WIFI_SETUP_SSID);
    wifiQr += ";P:";
    wifiQr += escapeWifiQrField(WIFI_SETUP_PASSWORD);
    wifiQr += ";;";

    QRCode qrcode;
    uint8_t qrcodeData[qrcode_getBufferSize(8)];
    if (qrcode_initText(&qrcode, qrcodeData, 8, ECC_LOW, wifiQr.c_str()) == 0) {
      const int16_t scale = 2;
      const int16_t qrSize = qrcode.size * scale;
      const int16_t startX = (gfx->width() - qrSize) / 2;
      const int16_t startY = 82;
      gfx->fillRoundRect(startX - 8, startY - 8, qrSize + 16, qrSize + 16, 8,
                         COLOR_TEXT_WHITE);

      for (uint8_t y = 0; y < qrcode.size; ++y) {
        for (uint8_t x = 0; x < qrcode.size; ++x) {
          if (qrcode_getModule(&qrcode, x, y))
            gfx->fillRect(startX + x * scale, startY + y * scale, scale, scale,
                          0x0000);
        }
      }
    } else {
      gfx->setTextSize(1);
      gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
      gfx->setCursor(126, 128);
      gfx->print("Wi-Fi QR unavailable");
    }
  }

  gfx->setTextSize(1);
  gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
  String ssidLabel = "Wi-Fi: ";
  ssidLabel += WIFI_SETUP_SSID;
  gfx->setCursor(180 - (ssidLabel.length() * 3), ready ? 192 : 190);
  gfx->print(ssidLabel);

  const String passwordPrefix = "Password: ";
  const String password = WIFI_SETUP_PASSWORD;
  const uint16_t maxLineChars = (gfx->width() - 48) / 6;
  const uint16_t firstPasswordChars = maxLineChars - passwordPrefix.length();
  String passwordLine = passwordPrefix + password.substring(0, firstPasswordChars);
  gfx->setCursor(180 - (passwordLine.length() * 3), 210);
  gfx->print(passwordLine);

  const bool passwordWraps = password.length() > firstPasswordChars;
  if (passwordWraps) {
    String passwordRemainder = password.substring(firstPasswordChars);
    gfx->setCursor(180 - (passwordRemainder.length() * 3), 222);
    gfx->print(passwordRemainder);
  }

  String portalLabel = ready ? "Open: " : "Starting Wi-Fi...";
  if (ready)
    portalLabel += ip;
  gfx->setCursor(180 - (portalLabel.length() * 3),
                 passwordWraps ? 244 : 232);
  gfx->print(portalLabel);

  gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
  gfx->setCursor(94, 296);
  gfx->print("Hold button 3s: Reset Wi-Fi");
}

void drawInfo() {
  if (!gfx)
    return;

  gfx->fillScreen(COLOR_BG);
  gfx->drawCircle(180, 180, 168, COLOR_SPOTIFY_GREEN);

  gfx->setTextSize(2);
  gfx->setTextColor(COLOR_SPOTIFY_GREEN, COLOR_BG);
  gfx->setCursor(114, 62);
  gfx->print("SYS INFO");

  gfx->setTextSize(1);
  gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);

  gfx->setCursor(76, 118);
  gfx->print("IP: ");
#if DUMMY_TEST_MODE
  gfx->print("Offline (Dummy)");
#else
  gfx->print(WiFi.localIP());
#endif

  gfx->setCursor(76, 146);
  gfx->print("Device ID: ");
  gfx->print(device_id);

  gfx->setCursor(76, 174);
  gfx->print("Free Heap: ");
  gfx->print(ESP.getFreeHeap());
  gfx->print(" B");

  gfx->setCursor(76, 202);
  gfx->print("Display: GC9B72 360x360");

  gfx->setCursor(76, 230);
  gfx->print("Firmware: ESP32xSpotify v0.7");

  gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
  gfx->setCursor(102, 280);
  gfx->print("Press button to return");
}

void setupUI() {
  ui.begin(gfx);
  ui.drawBootSplash();
  ui.invalidateCache();
  ui.drawStaticNowPlayingFrame();
  lastRenderedMode = MODE_PLAYING;
}

void loopUI() {
  switch (currentMode) {
  case MODE_MENU: {
    String val = getCurrentMenuValue();
    if (lastRenderedMode != MODE_MENU || menuIndex != lastMenuIndex ||
        val != lastMenuValue) {
      ui.drawMenuScreen(menuItems, (uint8_t)menuLen, (uint8_t)menuIndex,
                        val.c_str());
      lastMenuIndex = menuIndex;
      lastMenuValue = val;
      lastRenderedMode = MODE_MENU;
    }
    break;
  }

  case MODE_CONFIRM_RESET: {
    bool drawFrame = lastRenderedMode != MODE_CONFIRM_RESET;
    if (drawFrame || factoryResetSelected != lastFactoryResetSelected) {
      ui.drawFactoryResetConfirm(factoryResetSelected, drawFrame);
      lastFactoryResetSelected = factoryResetSelected;
      lastRenderedMode = MODE_CONFIRM_RESET;
    }
    break;
  }

  case MODE_INFO: {
    if (lastRenderedMode != MODE_INFO) {
      drawInfo();
      lastRenderedMode = MODE_INFO;
    }
    break;
  }

  case MODE_NETWORK_STATUS: {
    bool drawFrame = lastRenderedMode != MODE_NETWORK_STATUS;
    if (drawFrame || millis() - lastStatusFrame >= 1000) {
      drawNetworkStatus(drawFrame);
      lastStatusFrame = millis();
      lastRenderedMode = MODE_NETWORK_STATUS;
    }
    break;
  }

  case MODE_SPOTIFY_STATUS: {
    bool drawFrame = lastRenderedMode != MODE_SPOTIFY_STATUS;
    if (drawFrame || millis() - lastStatusFrame >= 1000) {
      drawSpotifyApiStatus(drawFrame);
      lastStatusFrame = millis();
      lastRenderedMode = MODE_SPOTIFY_STATUS;
    }
    break;
  }

  case MODE_CONFIG: {
    if (lastRenderedMode != MODE_CONFIG) {
      String qrUrl =
          String(relay_base_url) + "/login.php?device_id=" + String(device_id);
      ui.drawQRCodeScreen(qrUrl.c_str(), "Dummy QR (Press Btn)");
      lastRenderedMode = MODE_CONFIG;
    }
    break;
  }

  case MODE_CLOCK: {
    if (lastRenderedMode != MODE_CLOCK) {
      ui.invalidateCache();
      gfx->fillScreen(0x0000);
      lastRenderedMode = MODE_CLOCK;
      lastClockFrame = 0;
    }
    if (millis() - lastClockFrame >= 120) {
      lastClockFrame = millis();
      struct tm timeinfo;
      String timeStr = "--:--";
      String dateStr = "Syncing NTP";
      if (getLocalTime(&timeinfo, 0)) {
        char tBuf[10];
        char dBuf[16];
        strftime(tBuf, sizeof(tBuf), "%H:%M", &timeinfo);
        strftime(dBuf, sizeof(dBuf), "%d/%m/%Y", &timeinfo);
        timeStr = String(tBuf);
        dateStr = String(dBuf);
      } else {
#if DUMMY_TEST_MODE
        uint32_t totalSec = millis() / 1000;
        uint32_t hh = (12 + (totalSec / 3600)) % 24;
        uint32_t mm = (totalSec / 60) % 60;
        char tBuf[10];
        snprintf(tBuf, sizeof(tBuf), "%02lu:%02lu", (unsigned long)hh,
                 (unsigned long)mm);
        timeStr = String(tBuf);
        dateStr = getBuildDate();
#endif
      }
      ui.updateScreensaverClock(timeStr, dateStr, getTemperatureLabel());
    }
    break;
  }

  default: { // MODE_PLAYING
    if (lastRenderedMode != MODE_PLAYING) {
      ui.invalidateCache();
      ui.drawStaticNowPlayingFrame();
      lastRenderedMode = MODE_PLAYING;
      lastPlayingFrame = 0;
    }

    if (millis() - lastPlayingFrame >= 200) {
      lastPlayingFrame = millis();

      long dProg = currentProgress;
      if (isPlaying && lastServerUpdateMillis > 0) {
        dProg = lastServerProgress + (long)(millis() - lastServerUpdateMillis);
      }
      if (dProg < 0)
        dProg = 0;
      if (currentDuration > 0 && dProg > currentDuration)
        dProg = currentDuration;

      uint32_t safeDuration =
          (currentDuration > 0) ? (uint32_t)currentDuration : 1;
      ui.updateNowPlaying(currentSong, currentArtist, isPlaying,
                          (uint32_t)dProg, safeDuration, currentAlbumId,
                          currentCoverUrl, getTemperatureLabel());
    }
    break;
  }
  }
}
