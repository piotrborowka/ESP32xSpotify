#include "RoundUI.h"
#include "Globals.h"
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

namespace {
String transliteratePolish(const String &text) {
    String result;
    for (size_t i = 0; i < text.length();) {
        const uint8_t first = (uint8_t)text[i];
        if (first < 0x80) {
            result += (char)first;
            ++i;
            continue;
        }

        if (i + 1 >= text.length()) {
            result += '?';
            break;
        }

        const uint8_t second = (uint8_t)text[i + 1];
        if ((second & 0xC0) != 0x80) {
            result += '?';
            ++i;
            continue;
        }
        char replacement = '?';
        if (first == 0xC3 && second == 0x93) replacement = 'O';
        else if (first == 0xC3 && second == 0xB3) replacement = 'o';
        else if (first == 0xC4) {
            switch (second) {
            case 0x84: replacement = 'A'; break;
            case 0x85: replacement = 'a'; break;
            case 0x86: replacement = 'C'; break;
            case 0x87: replacement = 'c'; break;
            case 0x98: replacement = 'E'; break;
            case 0x99: replacement = 'e'; break;
            default: break;
            }
        } else if (first == 0xC5) {
            switch (second) {
            case 0x81: replacement = 'L'; break;
            case 0x82: replacement = 'l'; break;
            case 0x83: replacement = 'N'; break;
            case 0x84: replacement = 'n'; break;
            case 0x9A: replacement = 'S'; break;
            case 0x9B: replacement = 's'; break;
            case 0xB9: replacement = 'Z'; break;
            case 0xBA: replacement = 'z'; break;
            case 0xBB: replacement = 'Z'; break;
            case 0xBC: replacement = 'z'; break;
            default: break;
            }
        }

        result += replacement;
        i += (first & 0xE0) == 0xC0 ? 2 : 1;
        while (i < text.length() &&
               ((uint8_t)text[i] & 0xC0) == 0x80)
            ++i;
    }
    return result;
}

void drawLeftTriangle(Arduino_GFX *gfx, int16_t tipX, int16_t baseX,
                      int16_t cy, int16_t halfHeight, uint16_t color) {
    const int16_t width = baseX - tipX;
    for (int16_t dy = -halfHeight; dy <= halfHeight; ++dy) {
        int16_t inset = abs(dy) * width / halfHeight;
        gfx->fillRect(tipX + inset, cy + dy - 1, width - inset + 1, 2, color);
    }
}

void drawRightTriangle(Arduino_GFX *gfx, int16_t baseX, int16_t tipX,
                       int16_t cy, int16_t halfHeight, uint16_t color) {
    const int16_t width = tipX - baseX;
    for (int16_t dy = -halfHeight; dy <= halfHeight; ++dy) {
        int16_t inset = abs(dy) * width / halfHeight;
        gfx->fillRect(baseX, cy + dy - 1, width - inset + 1, 2, color);
    }
}

// Speaker with a plus or minus sign, 28 px wide and centred on (cx, cy).
void drawVolumeIcon(Arduino_GFX *gfx, int16_t cx, int16_t cy, bool isUp,
                    uint16_t color) {
    gfx->fillRect(cx - 14, cy - 4, 6, 9, color);
    drawLeftTriangle(gfx, cx - 12, cx, cy, 10, color);

    gfx->fillRect(cx + 4, cy - 1, 10, 3, color);
    if (isUp)
        gfx->fillRect(cx + 8, cy - 5, 3, 11, color);
}
} // namespace

void RoundUI::begin(Arduino_GFX *display) {
    _gfx = display;
    pinMode(TFT_BL, OUTPUT);
    setBrightness(115); // Safe default for ESP32-C3 3.3V LDO thermal headroom
    _gfx->begin(20000000); // 20 MHz SPI (reduce to 12000000 if long jumper wires cause noise)
    _gfx->fillScreen(COLOR_BG);
}

void RoundUI::setBrightness(uint8_t level) {
    analogWrite(TFT_BL, level);
}

void RoundUI::drawBootSplash() {
    _gfx->fillScreen(COLOR_BG);
    _gfx->drawCircle(180, 180, 168, COLOR_SPOTIFY_GREEN);

    const char *title = "ESP32xSpotify";
    _gfx->setTextSize(2);
    _gfx->setTextColor(COLOR_SPOTIFY_GREEN, COLOR_BG);
    _gfx->setCursor((_gfx->width() - strlen(title) * 12) / 2, 142);
    _gfx->print(title);

    const char *author = "by CodingWords";
    _gfx->setTextSize(1);
    _gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
    _gfx->setCursor((_gfx->width() - strlen(author) * 6) / 2 + 60, 174);
    _gfx->print(author);

    const int16_t barX = 48;
    const int16_t barY = 205;
    const int16_t barWidth = 264;
    _gfx->drawRoundRect(barX, barY, barWidth, 10, 5, COLOR_TRACK_GREY);
    const unsigned long splashDuration = 4000;
    unsigned long startTime = millis();
    int16_t lastProgress = 0;
    while (millis() - startTime < splashDuration) {
        int16_t progress = (int16_t)((millis() - startTime) *
                                     (barWidth - 4) / splashDuration);
        if (progress > lastProgress) {
            _gfx->fillRoundRect(barX + 2, barY + 2, progress, 6, 3,
                                COLOR_SPOTIFY_GREEN);
            lastProgress = progress;
        }
        delay(20);
    }
    _gfx->fillRoundRect(barX + 2, barY + 2, barWidth - 4, 6, 3,
                        COLOR_SPOTIFY_GREEN);
}

void RoundUI::invalidateCache() {
    _lastTitle      = "";
    _lastArtist     = "";
    _lastProgressAlbumId = "";
    _hasPlayState   = false;
    _lastArcAngle   = 185;
    _lastElapsedStr = "";
    _lastTotalStr   = "";
    _lastClockTime  = "";
    _lastClockDate  = "";
    _lastTemperature = "";
    _actionOverlayActive = false;
    _idlePromptDisplayed = false;
    lastAlbumId     = "";
}

void RoundUI::drawStaticNowPlayingFrame() {
    _actionOverlayActive = false;
    _idlePromptDisplayed = false;
    _gfx->fillScreen(COLOR_BG);

    // Top curved background track (185 deg left -> 270 deg top -> 355 deg right)
    _gfx->fillArc(180, 180, 156, 166, 185, 355, COLOR_TRACK_GREY);

    // Spotify icon + NOW PLAYING header above album art
    drawSpotifyBadge(180, 52);
    _gfx->setTextSize(1);
    _gfx->setTextColor(COLOR_SPOTIFY_GREEN, COLOR_BG);
    const char *header = "NOW PLAYING";
    int16_t headerX = 180 - (strlen(header) * 6) / 2;
    _gfx->setCursor(headerX, 68);
    _gfx->print(header);

    // Default album art placeholder until stream completes
    _gfx->fillRect(110, 88, 140, 140, COLOR_CARD_PLACEH);
    resetAlbumOverlayCache();
}

void RoundUI::showPlaybackAction(PlaybackAction action) {
    if (!_gfx)
        return;

    if (_actionOverlayActive)
        clearPlaybackAction();

    _actionOverlayActive = true;
    _actionOverlayUntil = millis() + 900;
    drawPlaybackActionGlyph(action);
}

void RoundUI::updateNowPlaying(
    const String &title,
    const String &artist,
    bool isPlaying,
    uint32_t progressMs,
    uint32_t durationMs,
    const String &albumId,
    const String &coverUrl,
    const String &temperature
) {
    bool trackChanged = title != _lastTitle || artist != _lastArtist ||
                        albumId != _lastProgressAlbumId;
    if (trackChanged)
        _lastProgressAlbumId = albumId;

    const bool albumChanged = albumId.length() > 0 && albumId != lastAlbumId;
    if (_actionOverlayActive &&
        (trackChanged || (int32_t)(millis() - _actionOverlayUntil) >= 0)) {
        clearPlaybackAction();
        if (title == "Paused / Idle")
            _idlePromptDisplayed = false;
    }

    bool arcRedrawn = drawTopProgressArc(progressMs, durationMs, trackChanged);
    drawTimeLabels(progressMs, durationMs, arcRedrawn);

    if (title != _lastTitle || artist != _lastArtist) {
        _lastTitle  = title;
        _lastArtist = artist;
        drawTrackMetadata(title, artist);
        _idlePromptDisplayed = false;
    }

    if (albumChanged) {
        lastAlbumId = albumId;
        streamAlbumCover(coverUrl, 110, 88, 140);
    }

    if (title == "Paused / Idle" && !_idlePromptDisplayed) {
        if (lastAlbumId.length() > 0 || albumChanged) {
            lastAlbumId = "";
            resetAlbumOverlayCache();
        }
        drawIdlePrompt();
    }

    if (!_hasPlayState || isPlaying != _lastPlaying ||
        volumeModeActive != _lastVolumeMode) {
        _hasPlayState = true;
        _lastVolumeMode = volumeModeActive;
        _lastPlaying  = isPlaying;
        drawTransportControls(isPlaying, volumeModeActive);
    }

    // Left side, between the track metadata and the previous button. The area
    // stays clear of the regions those two erase.
    if (temperature != _lastTemperature) {
        _lastTemperature = temperature;
        _gfx->fillRect(56, 286, 42, 12, COLOR_BG);
        drawTemperature(temperature, 77, 288, 1, COLOR_BG);
    }
}

void RoundUI::drawSpotifyBadge(int16_t cx, int16_t cy) {
    _gfx->fillCircle(cx, cy, 10, COLOR_SPOTIFY_GREEN);
    _gfx->drawFastHLine(cx - 5, cy - 3, 10, COLOR_BG);
    _gfx->drawFastHLine(cx - 4, cy,     8,  COLOR_BG);
    _gfx->drawFastHLine(cx - 3, cy + 3, 6,  COLOR_BG);
}

bool RoundUI::drawTopProgressArc(uint32_t progressMs, uint32_t durationMs,
                                 bool forceRedraw) {
    if (durationMs == 0) durationMs = 1;
    float ratio = constrain((float)progressMs / (float)durationMs, 0.0f, 1.0f);
    int16_t targetAngle = 185 + (int16_t)(ratio * 170.0f);

    if (!forceRedraw && targetAngle == _lastArcAngle)
        return false;

    if (forceRedraw || targetAngle < _lastArcAngle) {
        _gfx->fillArc(180, 180, 152, 170, 183, 357, COLOR_BG);
        _gfx->fillArc(180, 180, 156, 166, 185, 355, COLOR_TRACK_GREY);
        if (targetAngle > 185)
            _gfx->fillArc(180, 180, 156, 166, 185, targetAngle,
                          COLOR_SPOTIFY_GREEN);
    } else if (targetAngle > _lastArcAngle) {
        int16_t startAngle = max(185, _lastArcAngle - 2);
        _gfx->fillArc(180, 180, 156, 166, startAngle, targetAngle,
                      COLOR_SPOTIFY_GREEN);
    }
    _lastArcAngle = targetAngle;
    return true;
}

void RoundUI::drawTimeLabels(uint32_t progressMs, uint32_t durationMs,
                             bool forceRedraw) {
    String elapsed = formatMillis(progressMs);
    String total   = formatMillis(durationMs);

    _gfx->setTextSize(1);
    _gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);

    if (forceRedraw || elapsed != _lastElapsedStr) {
        _lastElapsedStr = elapsed;
        _gfx->fillRect(14, 178, 36, 10, COLOR_BG);
        _gfx->setCursor(16, 179);
        _gfx->print(elapsed);
    }

    if (forceRedraw || total != _lastTotalStr) {
        _lastTotalStr = total;
        _gfx->fillRect(310, 178, 36, 10, COLOR_BG);
        int16_t totalX = 344 - (total.length() * 6);
        _gfx->setCursor(totalX, 179);
        _gfx->print(total);
    }
}

void RoundUI::drawTrackMetadata(const String &title, const String &artist) {
    _gfx->fillRect(45, 240, 270, 44, COLOR_BG);

    String readableTitle = transliteratePolish(title.length() ? title : "Not Playing");
    String cleanTitle = fitText(readableTitle, 21);
    _gfx->setTextSize(2);
    _gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
    int16_t titleX = 180 - (cleanTitle.length() * 12) / 2;
    _gfx->setCursor(titleX, 242);
    _gfx->print(cleanTitle);

    String cleanArtist = fitText(transliteratePolish(artist), 36);
    _gfx->setTextSize(1);
    _gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
    int16_t artistX = 180 - (cleanArtist.length() * 6) / 2;
    _gfx->setCursor(artistX, 266);
    _gfx->print(cleanArtist);
}

void RoundUI::drawTransportControls(bool isPlaying, bool volumeMode) {
    const int16_t cy = 310;
    _gfx->fillRect(100, cy - 20, 160, 40, COLOR_BG);

    if (volumeMode) {
        drawVolumeIcon(_gfx, 128, cy, false, COLOR_TEXT_WHITE);
        drawVolumeIcon(_gfx, 232, cy, true, COLOR_TEXT_WHITE);
    } else {
        // Prev (double left triangle)
        drawLeftTriangle(_gfx, 120, 128, cy, 6, COLOR_TEXT_WHITE);
        drawLeftTriangle(_gfx, 128, 136, cy, 6, COLOR_TEXT_WHITE);
        // Next (double right triangle)
        drawRightTriangle(_gfx, 224, 232, cy, 6, COLOR_TEXT_WHITE);
        drawRightTriangle(_gfx, 232, 240, cy, 6, COLOR_TEXT_WHITE);
    }

    _gfx->fillCircle(180, cy, 16, COLOR_SPOTIFY_GREEN);
    _gfx->fillCircle(180, cy, 12, COLOR_BG);

    if (isPlaying) {
        _gfx->fillRect(175, cy - 6, 3, 12, COLOR_SPOTIFY_GREEN);
        _gfx->fillRect(182, cy - 6, 3, 12, COLOR_SPOTIFY_GREEN);
    } else {
        drawRightTriangle(_gfx, 176, 187, cy, 7, COLOR_SPOTIFY_GREEN);
    }
}

void RoundUI::drawTemperature(const String &temperature, int16_t cx, int16_t y,
                              uint8_t size, uint16_t background) {
    if (temperature.length() == 0)
        return;

    // The built-in font has no UTF-8 degree sign, so it is drawn as a circle.
    const int16_t charWidth = 6 * size;
    const int16_t x = cx - (int16_t)(temperature.length() + 2) * charWidth / 2;
    const int16_t degreeX = x + temperature.length() * charWidth;
    _gfx->setTextSize(size);
    _gfx->setTextColor(COLOR_TEXT_MUTED, background);
    _gfx->setCursor(x, y);
    _gfx->print(temperature);
    _gfx->drawCircle(degreeX + 2 * size, y + size, size, COLOR_TEXT_MUTED);
    _gfx->setCursor(degreeX + charWidth, y);
    _gfx->print("C");
}

void RoundUI::drawIdlePrompt() {
    if (_actionOverlayActive)
        clearPlaybackAction();

    _gfx->fillRect(110, 88, 140, 140, COLOR_CARD_PLACEH);
    _gfx->setTextSize(1);
    _gfx->setTextColor(COLOR_SPOTIFY_GREEN, COLOR_CARD_PLACEH);
    const char *line1 = "PLAY MUSIC ON";
    const char *line2 = "ANOTHER DEVICE";
    _gfx->setCursor(180 - (strlen(line1) * 6) / 2, 145);
    _gfx->print(line1);
    _gfx->setCursor(180 - (strlen(line2) * 6) / 2, 167);
    _gfx->print(line2);
    resetAlbumOverlayCache();
    _idlePromptDisplayed = true;
}

void RoundUI::cacheAlbumOverlayRow(const uint16_t *pixels, int16_t row,
                                   int16_t size) {
    const int16_t offset = (size - AlbumOverlayPatchSize) / 2;
    if (size < AlbumOverlayPatchSize || row < offset ||
        row >= offset + AlbumOverlayPatchSize)
        return;

    const int16_t cacheRow = row - offset;
    memcpy(&_albumOverlayBackup[cacheRow * AlbumOverlayPatchSize],
           pixels + offset, AlbumOverlayPatchSize * sizeof(uint16_t));
}

void RoundUI::resetAlbumOverlayCache() {
    for (int16_t i = 0; i < AlbumOverlayPatchSize * AlbumOverlayPatchSize; ++i)
        _albumOverlayBackup[i] = COLOR_CARD_PLACEH;
}

void RoundUI::clearPlaybackAction() {
    const int16_t patchX = 180 - AlbumOverlayPatchSize / 2;
    const int16_t patchY = 158 - AlbumOverlayPatchSize / 2;
    _gfx->draw16bitRGBBitmap(patchX, patchY, _albumOverlayBackup,
                             AlbumOverlayPatchSize, AlbumOverlayPatchSize);
    _actionOverlayActive = false;
}

void RoundUI::drawPlaybackActionGlyph(PlaybackAction action) {
    const int16_t centerX = 180;
    const int16_t centerY = 158;
    _gfx->fillCircle(centerX, centerY, 25, COLOR_SPOTIFY_GREEN);
    _gfx->fillCircle(centerX, centerY, 20, COLOR_BG);

    if (action == PlaybackAction::Play) {
        _gfx->fillTriangle(centerX - 6, centerY - 11, centerX - 6,
                           centerY + 11, centerX + 11, centerY,
                           COLOR_SPOTIFY_GREEN);
    } else if (action == PlaybackAction::Pause) {
        _gfx->fillRect(centerX - 8, centerY - 10, 5, 20,
                       COLOR_SPOTIFY_GREEN);
        _gfx->fillRect(centerX + 3, centerY - 10, 5, 20,
                       COLOR_SPOTIFY_GREEN);
    } else if (action == PlaybackAction::Next) {
        _gfx->fillTriangle(centerX - 8, centerY - 10, centerX - 8,
                           centerY + 10, centerX + 5, centerY,
                           COLOR_SPOTIFY_GREEN);
        _gfx->fillRect(centerX + 7, centerY - 10, 3, 20,
                       COLOR_SPOTIFY_GREEN);
    } else {
        _gfx->fillTriangle(centerX + 8, centerY - 10, centerX + 8,
                           centerY + 10, centerX - 5, centerY,
                           COLOR_SPOTIFY_GREEN);
        _gfx->fillRect(centerX - 10, centerY - 10, 3, 20,
                       COLOR_SPOTIFY_GREEN);
    }
}

void RoundUI::streamAlbumCover(const String &coverUrl, int16_t startX, int16_t startY, int16_t size) {
    if (coverUrl.length() == 0 || size <= 0 || size > 200) {
        _gfx->fillRect(startX, startY, size, size, COLOR_CARD_PLACEH);
        resetAlbumOverlayCache();
        return;
    }

#if DUMMY_TEST_MODE
    if (coverUrl.startsWith("dummy://")) {
        int variant = coverUrl.substring(8).toInt();
        uint16_t lineBuffer[200];
        int16_t half = size / 2;
        int32_t outerR2 = (int32_t)(half - 10) * (half - 10);
        int32_t innerR2 = 14 * 14;

        for (int16_t row = 0; row < size; row++) {
            int16_t dy = row - half;
            for (int16_t col = 0; col < size; col++) {
                int16_t dx = col - half;
                int32_t dist2 = (int32_t)dx * dx + (int32_t)dy * dy;
                uint8_t r = 0, g = 0, b = 0;

                if (variant % 3 == 0) {
                    // Emerald & teal vinyl disc
                    r = (uint8_t)(20 + (row * 30) / size);
                    g = (uint8_t)(40 + (col * 140) / size);
                    b = (uint8_t)(50 + (row * 90) / size);
                    if (dist2 < outerR2 && dist2 > innerR2) {
                        uint8_t groove = ((dist2 / 48) % 2) ? 28 : 16;
                        r = groove;
                        g = groove + 10;
                        b = groove;
                    } else if (dist2 <= innerR2) {
                        r = 29; g = 185; b = 84; // Spotify green label
                    }
                } else if (variant % 3 == 1) {
                    // Sunset orange-to-magenta gradient with ring
                    r = (uint8_t)(210 - (row * 90) / size);
                    g = (uint8_t)(60 + (col * 110) / size);
                    b = (uint8_t)(70 + (row * 140) / size);
                    if (dist2 < outerR2 && dist2 > (outerR2 - 900)) {
                        r = 255; g = 235; b = 180;
                    }
                } else {
                    // Deep indigo-to-cyan geometric wave
                    r = (uint8_t)(25 + (col * 45) / size);
                    g = (uint8_t)(40 + (row * 160) / size);
                    b = (uint8_t)(130 + ((row + col) * 110) / (2 * size));
                    if (((row + col) / 14) % 2 == 0 && dist2 < outerR2) {
                        g = min(255, g + 35);
                        b = min(255, b + 35);
                    }
                }

                lineBuffer[col] = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
            }
            cacheAlbumOverlayRow(lineBuffer, row, size);
            _gfx->draw16bitRGBBitmap(startX, startY + row, lineBuffer, size, 1);
        }
        return;
    }
#endif

    WiFiClientSecure secureClient;
    HTTPClient http;
    String endpoint = String(relay_base_url) + "/cover.php?size=" + String(size) + "&url=" + coverUrl;
    bool begun = false;
    if (endpoint.startsWith("https://")) {
        secureClient.setInsecure();
        begun = http.begin(secureClient, endpoint);
    } else {
        begun = http.begin(endpoint);
    }

    if (!begun) {
        _gfx->fillRect(startX, startY, size, size, COLOR_CARD_PLACEH);
        resetAlbumOverlayCache();
        return;
    }

    int httpCode = http.GET();

    if (httpCode == HTTP_CODE_OK) {
        NetworkClient *stream = http.getStreamPtr();
        const size_t rowBytes = size * sizeof(uint16_t);
        uint16_t lineBuffer[200];

        for (int16_t row = 0; row < size; row++) {
            size_t bytesRead = 0;
            uint8_t *bufPtr = reinterpret_cast<uint8_t *>(lineBuffer);
            unsigned long timeoutStart = millis();

            while (bytesRead < rowBytes && (millis() - timeoutStart < 1500)) {
                size_t avail = stream->available();
                if (avail > 0) {
                    int count = stream->readBytes(bufPtr + bytesRead, min(avail, rowBytes - bytesRead));
                    if (count > 0) {
                        bytesRead += count;
                        timeoutStart = millis();
                    }
                } else {
                    delay(1);
                }
            }

            if (bytesRead == rowBytes) {
                cacheAlbumOverlayRow(lineBuffer, row, size);
                _gfx->draw16bitRGBBitmap(startX, startY + row, lineBuffer, size, 1);
            } else {
                break;
            }
        }
    } else {
        _gfx->fillRect(startX, startY, size, size, COLOR_CARD_PLACEH);
        resetAlbumOverlayCache();
    }
    http.end();
}

void RoundUI::showVolumeAction(VolumeAction action) {
    if (!_gfx)
        return;

    if (_actionOverlayActive)
        clearPlaybackAction();

    _actionOverlayActive = true;
    _actionOverlayUntil = millis() + 900;
    drawVolumeActionGlyph(action);
}

void RoundUI::drawVolumeActionGlyph(VolumeAction action) {
    const int16_t centerX = 180;
    const int16_t centerY = 158;
    _gfx->fillCircle(centerX, centerY, 25, COLOR_SPOTIFY_GREEN);
    _gfx->fillCircle(centerX, centerY, 20, COLOR_BG);

    drawVolumeIcon(_gfx, centerX, centerY, action == VolumeAction::VolUp,
                   COLOR_SPOTIFY_GREEN);
}

void RoundUI::drawQRCodeScreen(const char *url, const char *subtitle) {
    _gfx->fillScreen(COLOR_BG);

    // The relay's login page asks the user to compare this ID before pairing.
    const char *idLabel = "DEVICE ID";
    _gfx->setTextSize(1);
    _gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
    _gfx->setCursor(180 - (strlen(idLabel) * 6) / 2, 30);
    _gfx->print(idLabel);
    _gfx->setTextSize(2);
    _gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
    _gfx->setCursor(180 - (strlen(device_id) * 12) / 2, 46);
    _gfx->print(device_id);

    QRCode qrcode;
    uint8_t qrcodeData[qrcode_getBufferSize(6)];
    qrcode_initText(&qrcode, qrcodeData, 6, ECC_LOW, url);

    const int16_t scale = 4;
    const int16_t qrSize = qrcode.size * scale;
    const int16_t startX = (360 - qrSize) / 2;
    const int16_t startY = 82;

    _gfx->fillRoundRect(startX - 10, startY - 10, qrSize + 20, qrSize + 20, 8, COLOR_TEXT_WHITE);

    for (uint8_t y = 0; y < qrcode.size; y++) {
        for (uint8_t x = 0; x < qrcode.size; x++) {
            if (qrcode_getModule(&qrcode, x, y)) {
                _gfx->fillRect(startX + x * scale, startY + y * scale, scale, scale, 0x0000);
            }
        }
    }

    _gfx->setTextSize(1);
    _gfx->setTextColor(COLOR_SPOTIFY_GREEN, COLOR_BG);
    int16_t subX = 180 - (strlen(subtitle) * 6) / 2;
    _gfx->setCursor(subX, 275);
    _gfx->print(subtitle);
}

void RoundUI::drawMenuScreen(const char *items[], uint8_t itemCount, uint8_t selectedIndex, const char *valueText) {
    _gfx->fillScreen(COLOR_BG);
    _gfx->drawCircle(180, 180, 168, COLOR_SPOTIFY_GREEN);

    _gfx->setTextSize(2);
    _gfx->setTextColor(COLOR_SPOTIFY_GREEN, COLOR_BG);
    _gfx->setCursor(132, 52);
    _gfx->print("SETTINGS");

    const uint8_t maxVisible = 4;
    uint8_t startIdx = 0;
    if (itemCount > maxVisible && selectedIndex >= maxVisible) {
        startIdx = selectedIndex - maxVisible + 1;
    }
    uint8_t endIdx = (uint8_t)min((int)itemCount, (int)(startIdx + maxVisible));

    _gfx->setTextSize(2);
    for (uint8_t i = startIdx; i < endIdx; i++) {
        int16_t y = 105 + (i - startIdx) * 38;
        if (i == selectedIndex) {
            _gfx->fillRoundRect(68, y - 6, 224, 28, 6, COLOR_SPOTIFY_GREEN);
            _gfx->setTextColor(0x0000, COLOR_SPOTIFY_GREEN);
        } else {
            _gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
        }
        _gfx->setCursor(82, y);
        _gfx->print(items[i]);
    }

    if (itemCount > maxVisible) {
        const int16_t trackX = 306;
        const int16_t trackY = 103;
        const int16_t trackHeight = 144;
        const int16_t thumbHeight = max(22, trackHeight * maxVisible / itemCount);
        const int16_t thumbTravel = trackHeight - thumbHeight;
        const int16_t thumbY =
            trackY + (thumbTravel * selectedIndex) / (itemCount - 1);
        _gfx->fillRoundRect(trackX, trackY, 4, trackHeight, 2, COLOR_TRACK_GREY);
        _gfx->fillRoundRect(trackX - 2, thumbY, 8, thumbHeight, 4,
                            COLOR_SPOTIFY_GREEN);
        if (selectedIndex > 0) {
            _gfx->fillTriangle(trackX + 2, trackY - 5, trackX - 3, trackY - 1,
                               trackX + 7, trackY - 1, COLOR_TEXT_MUTED);
        }
        if (selectedIndex + 1 < itemCount) {
            const int16_t arrowY = trackY + trackHeight + 5;
            _gfx->fillTriangle(trackX - 3, arrowY, trackX + 7, arrowY,
                               trackX + 2, arrowY + 4, COLOR_TEXT_MUTED);
        }
    }

    if (valueText && strlen(valueText) > 0) {
        _gfx->setTextSize(2);
        _gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
        int16_t valX = 180 - (strlen(valueText) * 12) / 2;
        _gfx->setCursor(valX, 285);
        _gfx->print(valueText);
    }
}

void RoundUI::drawFactoryResetConfirm(bool resetSelected, bool drawFrame) {
    auto printCentered = [this](const char *text, int16_t cx, int16_t y,
                                uint8_t size) {
        _gfx->setTextSize(size);
        _gfx->setCursor(cx - (int16_t)(strlen(text) * 6 * size) / 2, y);
        _gfx->print(text);
    };

    if (drawFrame) {
        _gfx->fillScreen(COLOR_BG);
        _gfx->drawCircle(180, 180, 168, COLOR_WARNING_RED);
        _gfx->setTextColor(COLOR_WARNING_RED, COLOR_BG);
        printCentered("FACTORY RESET?", 180, 78, 2);
        _gfx->setTextColor(COLOR_TEXT_WHITE, COLOR_BG);
        printCentered("This erases saved Wi-Fi,", 180, 128, 1);
        printCentered("unlinks Spotify and restores", 180, 144, 1);
        printCentered("default settings.", 180, 160, 1);
        _gfx->setTextColor(COLOR_TEXT_MUTED, COLOR_BG);
        printCentered("Turn to choose, press to confirm", 180, 272, 1);
    }

    const uint16_t cancelBg = resetSelected ? COLOR_TRACK_GREY : COLOR_SPOTIFY_GREEN;
    const uint16_t resetBg = resetSelected ? COLOR_WARNING_RED : COLOR_TRACK_GREY;
    _gfx->fillRoundRect(64, 200, 108, 40, 8, cancelBg);
    _gfx->setTextColor(resetSelected ? COLOR_TEXT_WHITE : 0x0000, cancelBg);
    printCentered("Cancel", 118, 212, 2);
    _gfx->fillRoundRect(188, 200, 108, 40, 8, resetBg);
    _gfx->setTextColor(COLOR_TEXT_WHITE, resetBg);
    printCentered("Reset", 242, 212, 2);
}

void RoundUI::updateScreensaverClock(const String &timeStr, const String &dateStr,
                                     const String &temperature) {
    if (timeStr == _lastClockTime && dateStr == _lastClockDate) {
        // Redraw only the temperature line, so the screen does not flash.
        if (temperature != _lastTemperature) {
            _lastTemperature = temperature;
            _gfx->fillRect(132, 238, 96, 20, 0x0000);
            drawTemperature(temperature, 180, 240, 2, 0x0000);
        }
        return;
    }
    _lastClockTime = timeStr;
    _lastClockDate = dateStr;
    _gfx->fillScreen(0x0000);

    _gfx->setTextSize(4);
    _gfx->setTextColor(COLOR_SPOTIFY_GREEN, 0x0000);
    int16_t timeX = (_gfx->width() - timeStr.length() * 24) / 2;
    _gfx->setCursor(timeX, 157);
    _gfx->print(timeStr);

    _gfx->setTextSize(2);
    _gfx->setTextColor(COLOR_TEXT_MUTED, 0x0000);
    int16_t dateX = (_gfx->width() - dateStr.length() * 12) / 2;
    _gfx->setCursor(dateX, 205);
    _gfx->print(dateStr);

    _lastTemperature = temperature;
    drawTemperature(temperature, 180, 240, 2, 0x0000);
}

String RoundUI::formatMillis(uint32_t ms) {
    uint32_t totalSec = ms / 1000;
    uint32_t mins = totalSec / 60;
    uint32_t secs = totalSec % 60;
    char buf[12];
    snprintf(buf, sizeof(buf), "%lu:%02lu", (unsigned long)mins, (unsigned long)secs);
    return String(buf);
}

String RoundUI::fitText(const String &text, uint8_t maxChars) {
    if (text.length() <= maxChars) return text;
    return text.substring(0, maxChars - 2) + "..";
}
