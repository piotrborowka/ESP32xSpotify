#ifndef CONFIGMANAGER_H
#define CONFIGMANAGER_H

#include <Arduino.h>

void setupConfig();
void saveConfig();
void resetConfig();
bool increaseWifiTransmitPower();
const char *getWifiTransmitPowerLabel();

#endif
