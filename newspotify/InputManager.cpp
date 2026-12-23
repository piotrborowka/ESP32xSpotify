#include "Globals.h"
#include "RoundUI.h"
#include "SpotifyManager.h" // To control playback
#include "EncoderHandler.h"
#include "ConfigManager.h"

void setupInputs() {
  Serial.printf("[INP] Encoders Initialized on Pins %d, %d, %d\n", ENC_CLK, ENC_DT,
                ENC_SW);
}

namespace {
// Longest gap between the two clicks of a double-click.
const unsigned long doubleClickGapMs = 300;

int rawButtonState = HIGH;
unsigned long buttonPressedAt = 0;
bool longPressHandled = false;
// A click was released on the playing screen; it is either a single click
// or the first half of a double-click.
bool waitingForSecondClick = false;
} // namespace

bool isButtonGesturePending() {
  return waitingForSecondClick || (buttonPressedAt != 0 && !longPressHandled);
}

void handleInputs() {
  static int stableButtonState = HIGH;
  static unsigned long rawButtonChangedAt = 0;
  // Set when a button press woke the screen: that press must not also act.
  static bool ignoreUntilRelease = false;
  static unsigned long lastReleaseTime = 0;
  static bool isSecondClick = false;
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
      isSecondClick = waitingForSecondClick;
      waitingForSecondClick = false;
    } else if (buttonPressedAt != 0) {
      // Button released
      unsigned long pressDuration = now - buttonPressedAt;
      if (!longPressHandled) {
        if (pressDuration >= 800) {
          longPressTriggered = true;
          longPressHandled = true;
        } else if (isSecondClick) {
          doubleClickTriggered = true;
        } else if (currentMode == MODE_PLAYING) {
          // Hold play/pause back until a double-click is ruled out.
          waitingForSecondClick = true;
          lastReleaseTime = now;
          lastInputTime = now;
        } else {
          shortPressTriggered = true;
        }
      }
      buttonPressedAt = 0;
    }
  }
  // A wake caused by a short glitch never debounces to LOW; release the guard.
  if (ignoreUntilRelease && stableButtonState == HIGH &&
      rawButtonState == HIGH && now - rawButtonChangedAt >= 30)
    ignoreUntilRelease = false;

  // No second click followed: it was a single click.
  if (waitingForSecondClick && rawButtonState == HIGH &&
      now - lastReleaseTime > doubleClickGapMs) {
    waitingForSecondClick = false;
    shortPressTriggered = true;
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
      waitingForSecondClick = false;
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
        // Volume mode: every detent counts, so fast turns move further
        if (adjustVolume(steps))
          ui.showVolumeAction(steps > 0 ? RoundUI::VolumeAction::VolUp
                                        : RoundUI::VolumeAction::VolDown);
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
        EncoderHandler::reset(); // One skip per turn
      }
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
    lastInputTime = millis();
    if (currentMode == MODE_PLAYING) {
      // The UI loop redraws the transport controls for the new mode.
      volumeModeActive = !volumeModeActive;
      Serial.printf("DOUBLE CLICK - Volume mode %s\n",
                    volumeModeActive ? "on" : "off");
    }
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
        // Fixed levels, then Auto, then back to the lowest level
        if (autoBrightness) {
          autoBrightness = false;
          currentBrightness = 51;
        } else if (currentBrightness + 51 > 255) {
          autoBrightness = true;
          currentBrightness = AUTO_BRIGHTNESS_MAX; // Until the first reading
        } else {
          currentBrightness += 51;
        }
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
