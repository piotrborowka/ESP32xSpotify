#include "SpotifyManager.h"
#include "ConfigManager.h"
#include "Globals.h"
#include "UIManager.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#if DUMMY_TEST_MODE
namespace {
struct DummyTrack {
  const char *title;
  const char *artist;
  const char *albumId;
  const char *coverUrl;
  int durationMs;
};

const DummyTrack dummyPlaylist[] = {
    {"Midnight City", "M83", "dummy_0", "dummy://0", 243000},
    {"Resonance", "HOME", "dummy_1", "dummy://1", 25000},
    {"Veridis Quo", "Daft Punk", "dummy_2", "dummy://2", 345000},
    {"A Walk", "Tycho", "dummy_3", "dummy://3", 315000},
};
const int dummyCount = sizeof(dummyPlaylist) / sizeof(dummyPlaylist[0]);
int dummyIdx = 0;

void applyDummyTrack(int idx) {
  dummyIdx = ((idx % dummyCount) + dummyCount) % dummyCount;
  const DummyTrack &t = dummyPlaylist[dummyIdx];
  currentSong = String(dummyIdx + 1) + "/" + String(dummyCount) + " " + t.title;
  currentArtist = t.artist;
  currentAlbumId = t.albumId;
  currentCoverUrl = t.coverUrl;
  currentDuration = t.durationMs;
  currentProgress = 0;
  lastServerProgress = 0;
  lastServerUpdateMillis = millis();
  isPlaying = true;
  Serial.printf("[DUMMY] Track %d/%d: %s - %s\n", dummyIdx + 1, dummyCount,
                t.artist, t.title);
}
} // namespace

void playPause() {
  long elapsed = lastServerProgress;
  if (isPlaying && lastServerUpdateMillis > 0) {
    elapsed += (long)(millis() - lastServerUpdateMillis);
  }
  if (elapsed < 0)
    elapsed = 0;
  if (elapsed > currentDuration)
    elapsed = currentDuration;

  currentProgress = (int)elapsed;
  lastServerProgress = elapsed;
  lastServerUpdateMillis = millis();
  isPlaying = !isPlaying;
  Serial.printf("[DUMMY] %s at %ld ms\n", isPlaying ? "Play" : "Pause",
                elapsed);
}

void nextTrack() { applyDummyTrack(dummyIdx + 1); }

void prevTrack() { applyDummyTrack(dummyIdx - 1); }

void volumeUp() {
  currentVolume = min(100, currentVolume + 10);
  Serial.printf("[DUMMY] Volume Up: %d%%\n", currentVolume);
}

void volumeDown() {
  currentVolume = max(0, currentVolume - 10);
  Serial.printf("[DUMMY] Volume Down: %d%%\n", currentVolume);
}

void setVolume(uint8_t percent) {
  currentVolume = constrain(percent, 0, 100);
  Serial.printf("[DUMMY] Volume Set: %d%%\n", currentVolume);
}

void setupSpotify() { applyDummyTrack(0); }

void loopSpotify() {
  if (isPlaying && lastServerUpdateMillis > 0) {
    long elapsed = lastServerProgress + (long)(millis() - lastServerUpdateMillis);
    if (elapsed >= currentDuration) {
      applyDummyTrack(dummyIdx + 1);
    }
  }
}
#else
namespace {
const unsigned long pollInterval = 3000;           // Poll every 3 seconds
const unsigned long spotifyRetryWindowMs = 15000UL;
const unsigned long refreshRetryBackoffMs = 30000UL; // After a failed refresh

unsigned long lastPollTime = 0;
bool accessTokenValid = false;
unsigned long tokenExpireTime = 0;
bool lastRefreshFailed = false;
unsigned long lastRefreshFailedAt = 0;

uint8_t consecutiveApiFailures = 0;
unsigned long apiFailureStartedAt = 0;

enum class PendingCommandKind { None, Play, Pause, Next, Previous };

struct PendingCommand {
  PendingCommandKind kind = PendingCommandKind::None;
  String trackId;
  int progress = 0;
  uint8_t retries = 0;
  unsigned long startedAt = 0;
};

PendingCommand pendingCommand;

bool accessTokenExpired() {
  return !accessTokenValid || (long)(millis() - tokenExpireTime) >= 0;
}

void recordSpotifyHttpResult(int httpCode) {
  if (httpCode >= 0) {
    consecutiveApiFailures = 0;
    apiFailureStartedAt = 0;
    spotifyApiRetryCount = 0;
    spotifyApiPersistentError = false;
    spotifyTxPowerWasRaised = false;
    return;
  }

  if (consecutiveApiFailures == 0)
    apiFailureStartedAt = millis();
  if (consecutiveApiFailures < SPOTIFY_MAX_RETRIES + 1)
    ++consecutiveApiFailures;
  spotifyApiRetryCount = consecutiveApiFailures > SPOTIFY_MAX_RETRIES
                             ? SPOTIFY_MAX_RETRIES
                             : consecutiveApiFailures;

  if (consecutiveApiFailures >= SPOTIFY_MAX_RETRIES + 1 &&
      millis() - apiFailureStartedAt >= spotifyRetryWindowMs) {
    spotifyApiPersistentError = true;
    bool raised = increaseWifiTransmitPower();
    spotifyTxPowerWasRaised = raised;
    Serial.printf("[Spotify] No response after %u retries; TX power %s\n",
                  (unsigned)SPOTIFY_MAX_RETRIES, raised ? "raised" : "unchanged");
    consecutiveApiFailures = 0;
    apiFailureStartedAt = millis();
    spotifyApiRetryCount = 0;
  }
}

String observedTrackKey() {
  if (currentTrackId.length() > 0)
    return currentTrackId;
  return currentSong + "\n" + currentArtist;
}

bool pendingCommandWasApplied() {
  const bool trackChanged = observedTrackKey() != pendingCommand.trackId;
  switch (pendingCommand.kind) {
  case PendingCommandKind::Play:
    return isPlaying;
  case PendingCommandKind::Pause:
    return !isPlaying;
  case PendingCommandKind::Next:
  case PendingCommandKind::Previous:
    return (trackChanged && currentSong != "Paused / Idle") ||
           (pendingCommand.progress > 5000 &&
            currentProgress < pendingCommand.progress - 3000);
  case PendingCommandKind::None:
    return true;
  }
  return false;
}

bool pendingCommandCanRetry() {
  switch (pendingCommand.kind) {
  case PendingCommandKind::Play:
  case PendingCommandKind::Pause:
    return true;
  case PendingCommandKind::Next:
  case PendingCommandKind::Previous:
    return currentSong != "Paused / Idle" &&
           observedTrackKey() == pendingCommand.trackId &&
           currentProgress >= pendingCommand.progress + 3000;
  case PendingCommandKind::None:
    return false;
  }
  return false;
}

void clearPendingCommand() {
  pendingCommand = PendingCommand();
  spotifyCommandVerificationPending = false;
  spotifyCommandRetryCount = 0;
}

// Send a player command (play/pause/next/previous) straight to Spotify.
int sendSpotifyCommand(const char *endpoint, const char *method) {
  if (strlen(spotify_access_token) < 10)
    return -1;

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;

  String url = String("https://api.spotify.com/v1/me/player/") + endpoint;

  if (http.begin(client, url)) {
    http.setTimeout(3000);
    http.addHeader("Authorization", String("Bearer ") + spotify_access_token);
    http.addHeader("Content-Length", "0"); // Fix 411 Length Required

    // Spotify picks the active device; no device_id is sent.
    int httpCode = http.sendRequest(method, "");
    Serial.printf("[SPT] Command %s: %d\n", endpoint, httpCode);
    recordSpotifyHttpResult(httpCode);

    if (httpCode == 401)
      accessTokenValid = false; // Force refresh
    http.end();
    return httpCode;
  }
  Serial.printf("[SPT] Command %s: request could not be initialized\n", endpoint);
  recordSpotifyHttpResult(-1);
  return -1;
}

// Send a command; if it fails at the transport level, verify it against the
// next polls and retry while the playback state shows it was not applied.
void issueCommand(PendingCommandKind kind, const char *endpoint,
                  const char *method, unsigned long pollDelayMs) {
  int httpCode = sendSpotifyCommand(endpoint, method);
  if (httpCode >= 0) {
    spotifyCommandPersistentError = false;
  } else {
    pendingCommand.kind = kind;
    pendingCommand.trackId = observedTrackKey();
    pendingCommand.progress = currentProgress;
    pendingCommand.retries = 0;
    pendingCommand.startedAt = millis();
    spotifyCommandVerificationPending = true;
    spotifyCommandRetryCount = 0;
  }
  // Poll again soon so the UI reflects the result.
  lastPollTime = millis() - pollInterval + pollDelayMs;
}

void processPendingCommand(bool stateValid) {
  if (!spotifyCommandVerificationPending)
    return;

  if (stateValid && pendingCommandWasApplied()) {
    Serial.println("[Spotify] Command confirmed by playback state");
    spotifyCommandPersistentError = false;
    clearPendingCommand();
    return;
  }

  if (!stateValid)
    return;

  if (millis() - pendingCommand.startedAt >= spotifyRetryWindowMs) {
    spotifyCommandPersistentError = true;
    bool raised = increaseWifiTransmitPower();
    spotifyTxPowerWasRaised = raised;
    Serial.printf("[Spotify] Command unconfirmed after %u retries; TX power %s\n",
                  (unsigned)SPOTIFY_MAX_RETRIES, raised ? "raised" : "unchanged");
    clearPendingCommand();
    return;
  }

  if (pendingCommand.retries >= SPOTIFY_MAX_RETRIES ||
      !pendingCommandCanRetry())
    return;

  const char *endpoint = nullptr;
  const char *method = "POST";
  switch (pendingCommand.kind) {
  case PendingCommandKind::Play:
    endpoint = "play";
    method = "PUT";
    break;
  case PendingCommandKind::Pause:
    endpoint = "pause";
    method = "PUT";
    break;
  case PendingCommandKind::Next:
    endpoint = "next";
    break;
  case PendingCommandKind::Previous:
    endpoint = "previous";
    break;
  case PendingCommandKind::None:
    clearPendingCommand();
    return;
  }

  ++pendingCommand.retries;
  spotifyCommandRetryCount = pendingCommand.retries;
  Serial.printf("[Spotify] State confirms command not applied; retry %u/%u\n",
                pendingCommand.retries, (unsigned)SPOTIFY_MAX_RETRIES);
  const int httpCode = sendSpotifyCommand(endpoint, method);
  lastPollTime = millis();
  if (httpCode >= 0)
    clearPendingCommand();
}

// The refresh token was revoked or is no longer valid. Forget it and reboot;
// setupConfig() then finds no token and shows the pairing QR code.
void unlinkSpotifyAccount() {
  Serial.println("[Spotify] Refresh token rejected (invalid_grant); re-pairing");
  memset(spotify_refresh_token, 0, sizeof(spotify_refresh_token));
  memset(spotify_access_token, 0, sizeof(spotify_access_token));
  saveConfig();
  drawStatus("SPOTIFY UNLINKED", "Re-pairing...");
  delay(2000);
  ESP.restart();
}

bool refreshSpotifyToken() {
  if (strlen(spotify_refresh_token) < 5) {
    Serial.println("[Spotify] Missing Token. Skipping refresh.");
    return false;
  }

  Serial.println("[Spotify] Refreshing Token via Relay...");

  WiFiClientSecure client;
  client.setInsecure(); // Skip cert check
  HTTPClient http;

  // The relay holds the client secret and does the exchange for us.
  String url = String(relay_base_url) + "/refresh.php";

  if (!http.begin(client, url)) {
    Serial.println("[Spotify] Refresh request could not be initialized");
    return false;
  }

  http.setTimeout(5000);
  http.addHeader("Content-Type", "application/json");

  JsonDocument payloadDoc;
  payloadDoc["refresh_token"] = spotify_refresh_token;
  String payload;
  serializeJson(payloadDoc, payload);

  int httpCode = http.POST(payload);
  String response = httpCode > 0 ? http.getString() : String();
  http.end();

  JsonDocument doc;
  const bool parsed = !deserializeJson(doc, response);

  if (httpCode == 200 && parsed && doc["access_token"].is<const char *>()) {
    const char *newToken = doc["access_token"];
    int expiresIn = doc["expires_in"] | 3600;

    strncpy(spotify_access_token, newToken, sizeof(spotify_access_token) - 1);
    spotify_access_token[sizeof(spotify_access_token) - 1] = 0;
    tokenExpireTime = millis() + (unsigned long)expiresIn * 1000UL - 60000UL;
    accessTokenValid = true;

    // Spotify may rotate the refresh token; persist the new one.
    if (doc["refresh_token"].is<const char *>() &&
        strlen(doc["refresh_token"].as<const char *>()) > 0) {
      const char *newRefresh = doc["refresh_token"];
      strncpy(spotify_refresh_token, newRefresh,
              sizeof(spotify_refresh_token) - 1);
      spotify_refresh_token[sizeof(spotify_refresh_token) - 1] = 0;
      shouldSaveConfig = true;
      Serial.println("[Spotify] Refresh Token Rotated!");
    }

    Serial.println("[Spotify] Token Refreshed!");
    return true;
  }

  Serial.printf("[Spotify] Refresh Failed: %d\n", httpCode);
  if (response.length())
    Serial.println(response);

  if (httpCode == 400 && parsed && doc["error"] == "invalid_grant")
    unlinkSpotifyAccount(); // Does not return

  return false;
}

int getSpotifyCurrentData() {
  if (accessTokenExpired()) {
    // Back off after a failed refresh instead of retrying on every poll.
    if (lastRefreshFailed &&
        millis() - lastRefreshFailedAt < refreshRetryBackoffMs)
      return -1;
    lastRefreshFailed = !refreshSpotifyToken();
    if (lastRefreshFailed) {
      lastRefreshFailedAt = millis();
      return -1;
    }
  }

  if (strlen(spotify_access_token) < 10)
    return -1;

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;

  String url = "https://api.spotify.com/v1/me/player/currently-playing";

  if (http.begin(client, url)) {
    http.setTimeout(3000);
    http.addHeader("Authorization", "Bearer " + String(spotify_access_token));

    unsigned long requestStartedAt = millis();
    int httpCode = http.GET();
    spotifyApiLastLatencyMs = millis() - requestStartedAt;
    spotifyApiLastStatus = httpCode;
    spotifyApiHasResult = true;
    if (httpCode == 200) {
      String response = http.getString();

      JsonDocument doc;
      DeserializationError error = deserializeJson(doc, response);

      if (!error) {
        isPlaying = doc["is_playing"] | false;
        currentProgress = doc["progress_ms"] | 0;

        JsonObject item = doc["item"];
        if (item) {
          currentTrackId = item["id"] | "";
          if (currentTrackId.length() == 0)
            currentTrackId = item["uri"] | "";
          currentSong = item["name"] | "";
          currentDuration = item["duration_ms"] | 1;

          JsonArray artists = item["artists"];
          if (artists.size() > 0) {
            currentArtist = artists[0]["name"] | "";
          }

        JsonObject album = item["album"];
        if (album) {
          currentAlbumId = album["id"] | "";

          JsonArray images = album["images"];
          if (images.size() > 1) {
            currentCoverUrl = images[1]["url"] | "";
          } else if (images.size() > 0) {
            currentCoverUrl = images[0]["url"] | "";
          } else {
            currentCoverUrl = "";
          }
        }
        JsonObject device = doc["device"];
        if (device) {
          currentVolume = device["volume_percent"] | 50;
        }
        } else {
          currentTrackId = "";
          currentSong = "Paused / Idle";
          currentArtist = "";
        }

        // Dead Reckoning Sync
        // Only sync if significant drift, first poll, or new track
        long newProgress = currentProgress;
        if (lastServerProgress < 0 ||
            abs(newProgress - lastServerProgress) > 1000 ||
            newProgress < lastServerProgress) {
          lastServerProgress = newProgress;
          lastServerUpdateMillis = millis();
        }
        processPendingCommand(true);
      } else {
        processPendingCommand(false);
      }
    } else if (httpCode == 204) {
      // Nothing playing
      isPlaying = false;
      currentSong = "Paused / Idle";
      currentArtist = "";
      currentAlbumId = "";
      currentCoverUrl = "";
      currentProgress = 0;
      currentDuration = 1;
      currentTrackId = "";
      processPendingCommand(true);
    } else {
      Serial.printf("[Spotify] API Error: %d\n", httpCode);
      processPendingCommand(false);
      if (httpCode == 401)
        accessTokenValid = false; // Force refresh next time
    }
    recordSpotifyHttpResult(httpCode);
    http.end();
    return httpCode;
  }

  spotifyApiLastStatus = -1;
  spotifyApiLastLatencyMs = 0;
  spotifyApiHasResult = true;
  recordSpotifyHttpResult(-1);
  processPendingCommand(false);
  return -1;
}
} // namespace

void playPause() {
  const bool shouldPlay = !isPlaying;
  issueCommand(shouldPlay ? PendingCommandKind::Play : PendingCommandKind::Pause,
               shouldPlay ? "play" : "pause", "PUT", 500);
  isPlaying = shouldPlay; // Optimistic; the next poll corrects it
}

void nextTrack() {
  issueCommand(PendingCommandKind::Next, "next", "POST", 1000);
}

void prevTrack() {
  issueCommand(PendingCommandKind::Previous, "previous", "POST", 1000);
}

int sendVolumeCommand(uint8_t percent) {
  if (strlen(spotify_access_token) < 10)
    return -1;

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;

  String url = "https://api.spotify.com/v1/me/player/volume?volume_percent=" + String(percent);

  if (http.begin(client, url)) {
    http.setTimeout(3000);
    http.addHeader("Authorization", String("Bearer ") + spotify_access_token);
    http.addHeader("Content-Length", "0");

    int httpCode = http.sendRequest("PUT", "");
    Serial.printf("[SPT] Volume %d%%: %d\n", percent, httpCode);
    recordSpotifyHttpResult(httpCode);

    if (httpCode == 401)
      accessTokenValid = false;
    http.end();
    return httpCode;
  }
  Serial.printf("[SPT] Volume %d%%: request could not be initialized\n", percent);
  recordSpotifyHttpResult(-1);
  return -1;
}

void volumeUp() {
  uint8_t newVol = min(100, currentVolume + 10);
  int httpCode = sendVolumeCommand(newVol);
  if (httpCode >= 0) {
    currentVolume = newVol;
  }
}

void volumeDown() {
  uint8_t newVol = max(0, currentVolume - 10);
  int httpCode = sendVolumeCommand(newVol);
  if (httpCode >= 0) {
    currentVolume = newVol;
  }
}

void setVolume(uint8_t percent) {
  uint8_t newVol = constrain(percent, 0, 100);
  int httpCode = sendVolumeCommand(newVol);
  if (httpCode >= 0) {
    currentVolume = newVol;
  }
}

void setupSpotify() {
  // Initial token fetch if we are paired
  if (strlen(spotify_refresh_token) > 5) {
    refreshSpotifyToken();
  }
}

void loopSpotify() {
  if (millis() - lastPollTime > pollInterval) {
    (void)getSpotifyCurrentData();
    lastPollTime = millis();
  }
}
#endif
