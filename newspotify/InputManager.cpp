#include "Globals.h"
#include "RoundUI.h"
#include "SpotifyManager.h" // To control playback
#include "EncoderHandler.h"
#include "ConfigManager.h"

void setupInputs() {
  Serial.printf("[INP] Encoders Initialized on Pins %d, %d, %d\n", ENC_CLK, ENC_DT,
                ENC_SW);
}

void handleInputs() {
  static int rawButtonState = HIGH;
  static int stableButtonState = HIGH;
  static unsigned long rawButtonChangedAt = 0;
  static unsigned long buttonPressedAt = 0;
  static bool longPressHandled = false;
  // Set when a button press woke the screen: that press must not also act.
  static bool ignoreUntilRelease = false;
  // Double-click detection
  static unsigned long lastReleaseTime = 0;
  static bool waitingForDoubleClick = false;
  bool shortPressTriggered = false;
  bool longPressTriggered = false;
  bool doubleClickTriggered = false;
  unsigned long now = millis();
  int16_t steps = EncoderHandler::consumeDetents();

  int buttonState = digitalRead(ENC_SW);
  if (buttonState != rawButtonState) {
    rawButtonState = buttonState;
    rawButtonChangedAt = now;
  }
  if (now - rawButtonChangedAt >= 30 &&
      stableButtonState != rawButtonState) {
    stableButtonState = rawButtonState;
    if (ignoreUntilRelease) {
      if (stableButtonState == HIGH)
        ignoreUntilRelease = false;
    } else if (stableButtonState == LOW) {
      buttonPressedAt = now;
      longPressHandled = false;
    } else if (buttonPressedAt != 0) {
      // Button released
      unsigned long pressDuration = now - buttonPressedAt;
      if (!longPressHandled && pressDuration >= 800) {
        longPressTriggered = true;
        longPressHandled = true;
      } else {
        // Check for double-click
        if (waitingForDoubleClick && now - lastReleaseTime <= 400) {
          doubleClickTriggered = true;
          waitingForDoubleClick = false;
        } else {
          waitingForDoubleClick = true;
          lastReleaseTime = now;
        }
        shortPressTriggered = !longPressHandled && !doubleClickTriggered;
      }
      buttonPressedAt = 0;
    }
  }
  // A wake caused by a short glitch never debounces to LOW; release the guard.
  if (ignoreUntilRelease && stableButtonState == HIGH &&
      rawButtonState == HIGH && now - rawButtonChangedAt >= 30)
    ignoreUntilRelease = false;

  // Handle double-click timeout (if waiting for double-click but timeout expired)
  if (waitingForDoubleClick && now - lastReleaseTime > 400) {
    waitingForDoubleClick = false;
  }

  if (stableButtonState == LOW && buttonPressedAt != 0 &&
      !longPressHandled && now - buttonPressedAt >= 800) {
    longPressTriggered = true;
    longPressHandled = true;
  }

  // Wake Logic
  if (currentMode == MODE_CLOCK) {
    if (steps != 0 || buttonState == LOW || shortPressTriggered || doubleClickTriggered) {
      currentMode = MODE_PLAYING;
      lastInputTime = millis();
      // Consume input to prevent accidental action
      if (buttonState == LOW)
        ignoreUntilRelease = true;
      buttonPressedAt = 0;
      shortPressTriggered = false;
      longPressTriggered = false;
      doubleClickTriggered = false;
      waitingForDoubleClick = false;
      ui.invalidateCache();
      ui.drawStaticNowPlayingFrame();
      return;
    }
  }

  // 1. ROTATION
  if (steps != 0) {
    lastInputTime = millis();
    if (currentMode == MODE_MENU) {
      while (steps > 0) {
        if (++menuIndex >= menuLen)
          menuIndex = 0;
        --steps;
      }
      while (steps < 0) {
        if (--menuIndex < 0)
          menuIndex = menuLen - 1;
        ++steps;
      }
    } else if (currentMode == MODE_CONFIRM_RESET) {
      factoryResetSelected = steps > 0; // Right: Reset, left: Cancel
    } else if (currentMode == MODE_PLAYING) {
      if (volumeModeActive) {
        // Volume mode: encoder controls volume
        if (steps > 0) {
          Serial.println("Volume Up");
          ui.showVolumeAction(RoundUI::VolumeAction::VolUp);
          volumeUp();
        } else {
          Serial.println("Volume Down");
          ui.showVolumeAction(RoundUI::VolumeAction::VolDown);
          volumeDown();
        }
      } else {
        // Navigation mode: encoder skips tracks
        if (steps > 0) {
          Serial.println("Skip Next");
          ui.showPlaybackAction(RoundUI::PlaybackAction::Next);
          nextTrack();
        } else {
          Serial.println("Skip Prev");
          ui.showPlaybackAction(RoundUI::PlaybackAction::Previous);
          prevTrack();
        }
      }
      EncoderHandler::reset();
    }
  }

  // ACTIONS
  if (longPressTriggered) {
    Serial.println("LONG PRESS");

    if (currentMode == MODE_MENU || currentMode == MODE_INFO ||
        currentMode == MODE_CONFIG || currentMode == MODE_NETWORK_STATUS ||
        currentMode == MODE_SPOTIFY_STATUS ||
        currentMode == MODE_CONFIRM_RESET) {
      currentMode = MODE_PLAYING; // Exit
    } else {
      currentMode = MODE_MENU; // Enter Menu
      menuIndex = 0;
    }
  }

  if (doubleClickTriggered) {
    Serial.println("DOUBLE CLICK - Toggle Volume Mode");
    volumeModeActive = !volumeModeActive;
    lastInputTime = millis();
    if (volumeModeActive) {
      ui.showVolumeAction(RoundUI::VolumeAction::VolUp);
    } else {
      ui.showPlaybackAction(RoundUI::PlaybackAction::Next);
    }
    // Force UI refresh to update transport controls
    ui.invalidateCache();
  }

  if (shortPressTriggered) {
    Serial.println("SHORT PRESS");
    lastInputTime = millis();

    if (currentMode == MODE_PLAYING) {
      // Toggle Play/Pause
      ui.showPlaybackAction(isPlaying ? RoundUI::PlaybackAction::Pause
                                      : RoundUI::PlaybackAction::Play);
      playPause();
    } else if (currentMode == MODE_MENU) {
      String item = String(menuItems[menuIndex]);

      if (item == "Exit")
        currentMode = MODE_PLAYING;
      else if (item == "Reboot")
        ESP.restart();
      else if (item == "Factory Reset") {
        factoryResetSelected = false; // Always start on Cancel
        currentMode = MODE_CONFIRM_RESET;
      } else if (item == "Info")
        currentMode = MODE_INFO;
      else if (item == "Wi-Fi / NTP")
        currentMode = MODE_NETWORK_STATUS;
      else if (item == "Spotify API")
        currentMode = MODE_SPOTIFY_STATUS;
      else if (item == "Brightness") {
        currentBrightness += 51;
        if (currentBrightness > 255)
          currentBrightness = 51;
        ui.setBrightness(currentBrightness);
        saveConfig();
      } else if (item == "Screensaver") {
        if (screensaverTimeout == 5000)
          screensaverTimeout = 15000;
        else if (screensaverTimeout == 15000)
          screensaverTimeout = 30000;
        else if (screensaverTimeout == 30000)
          screensaverTimeout = 60000;
        else
          screensaverTimeout = 5000;
        saveConfig();
      } else if (item == "TX Power") {
        increaseWifiTransmitPower();
      }
    } else if (currentMode == MODE_CONFIRM_RESET) {
      if (!factoryResetSelected)
        currentMode = MODE_MENU;
      else
#if DUMMY_TEST_MODE
        currentMode = MODE_CONFIG; // Preview QR code screen in dummy mode
#else
        resetConfig();
#endif
    } else if (currentMode == MODE_INFO || currentMode == MODE_CONFIG ||
               currentMode == MODE_NETWORK_STATUS ||
               currentMode == MODE_SPOTIFY_STATUS) {
      currentMode = MODE_MENU; // Back to Menu
    }
  }
}
