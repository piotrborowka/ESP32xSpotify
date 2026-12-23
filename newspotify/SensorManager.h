#pragma once
#include <Arduino.h>

// ALS-PT19 light sensor (auto brightness) and AHT30 temperature sensor.
void setupSensors();
// Never blocks: measurements are started and collected on separate calls.
void loopSensors();

// Temperature in Celsius with one decimal, such as "22.4". Empty while there is
// no valid reading, for example when the sensor is not connected.
const String &getTemperatureLabel();
