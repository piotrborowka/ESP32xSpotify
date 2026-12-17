#ifndef UIMANAGER_H
#define UIMANAGER_H

#include <Arduino.h>

void setupUI();
void loopUI();
void drawInfo();                                  // System Info Screen
void drawStatus(String line1, String line2 = ""); // Simple Message
void drawWifiConnectionProgress(uint8_t attempt, uint8_t total,
                                const char *txPower, uint8_t secondsRemaining);
void drawWifiHotspotStatus(const String &ip, bool ready);

#endif
