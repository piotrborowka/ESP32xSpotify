#pragma once
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include "qrcode.h"

// RGB565 Palette for 360x360 GC9B72 TFT
#define COLOR_BG            0x0841  // Deep TFT charcoal (#080808)
#define COLOR_TRACK_GREY    0x3186  // Unfilled arc track (#303030)
#define COLOR_SPOTIFY_GREEN 0x1DE8  // Spotify green (#1DB954)
#define COLOR_WARNING_RED   0xD8E4  // Destructive actions (#D81C20)
#define COLOR_TEXT_WHITE    0xFFFF
#define COLOR_TEXT_MUTED    0xB596  // Light grey (#B3B3B3)
#define COLOR_CARD_PLACEH   0x2104  // Album placeholder box

class RoundUI {
public:
    enum class PlaybackAction : uint8_t { Play, Pause, Next, Previous };
    enum class VolumeAction : uint8_t { VolDown, VolUp };

    void begin(Arduino_GFX *display);
    void setBrightness(uint8_t level); // 0 - 255
    void drawBootSplash();
    void drawStaticNowPlayingFrame();
    void showPlaybackAction(PlaybackAction action);
    void showVolumeAction(VolumeAction action);
    void updateNowPlaying(
        const String &title,
        const String &artist,
        bool isPlaying,
        uint32_t progressMs,
        uint32_t durationMs,
        const String &albumId,
        const String &coverUrl,
        const String &temperature // Celsius; empty hides it
    );
    void drawQRCodeScreen(const char *url, const char *subtitle = "Scan to Link Spotify");
    void drawMenuScreen(const char *items[], uint8_t itemCount, uint8_t selectedIndex, const char *valueText);
    void drawFactoryResetConfirm(bool resetSelected, bool drawFrame);
    void updateScreensaverClock(const String &timeStr, const String &dateStr,
                                const String &temperature);
    void invalidateCache();

private:
    static const int16_t AlbumOverlayPatchSize = 52;
    Arduino_GFX *_gfx = nullptr;
    uint16_t _albumOverlayBackup[AlbumOverlayPatchSize * AlbumOverlayPatchSize] = {};
    bool _actionOverlayActive = false;
    bool     _idlePromptDisplayed = false;
    uint32_t _actionOverlayUntil = 0;

    String   _lastTitle      = "";
    String   _lastArtist     = "";
    String   _lastProgressAlbumId = "";
    bool     _lastPlaying    = false;
    bool     _lastVolumeMode = false;
    bool     _hasPlayState   = false;
    int16_t  _lastArcAngle   = 185;
    String   _lastElapsedStr = "";
    String   _lastTotalStr   = "";

    String   _lastClockTime = "";
    String   _lastClockDate = "";
    String   _lastTemperature = ""; // Shown on the current screen

    void drawSpotifyBadge(int16_t cx, int16_t cy);
    bool drawTopProgressArc(uint32_t progressMs, uint32_t durationMs,
                            bool forceRedraw);
    void drawTimeLabels(uint32_t progressMs, uint32_t durationMs,
                        bool forceRedraw);
    void drawTrackMetadata(const String &title, const String &artist);
    void drawTransportControls(bool isPlaying, bool volumeMode);
    void drawTemperature(const String &temperature, int16_t cx, int16_t y,
                         uint8_t size, uint16_t background);
    void drawIdlePrompt();
    void cacheAlbumOverlayRow(const uint16_t *pixels, int16_t row,
                              int16_t size);
    void resetAlbumOverlayCache();
    void clearPlaybackAction();
    void drawPlaybackActionGlyph(PlaybackAction action);
    void drawVolumeActionGlyph(VolumeAction action);
    void streamAlbumCover(const String &coverUrl, int16_t x, int16_t y, int16_t size);
    String formatMillis(uint32_t ms);
    String fitText(const String &text, uint8_t maxChars);
};
