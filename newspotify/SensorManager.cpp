#include "SensorManager.h"
#include "Globals.h"
#include "RoundUI.h"
#include <Wire.h>
#include <math.h>

namespace {
// ---------- ALS-PT19 / auto brightness ----------
const unsigned long alsSampleIntervalMs = 100;
const unsigned long fadeStepIntervalMs = 20;
const float alsSmoothing = 0.1f; // Weight of each new sample
const int targetDeadband = 3;    // Ignore smaller changes, so it does not hunt

bool autoWasActive = false;
bool hasLightReading = false;
float smoothedMv = 0;
int targetLevel = AUTO_BRIGHTNESS_MAX;
int appliedLevel = AUTO_BRIGHTNESS_MAX;
unsigned long lastAlsSampleAt = 0;
unsigned long lastFadeStepAt = 0;

// Perceived brightness is roughly logarithmic, so the mapping is too.
int levelForLight(float mv) {
  const float light = max(mv - ALS_OFFSET_MV, (float)ALS_DARK_MV);
  const float ratio = logf(light / ALS_DARK_MV) /
                      logf((float)ALS_BRIGHT_MV / ALS_DARK_MV);
  return AUTO_BRIGHTNESS_MIN +
         (int)lroundf(constrain(ratio, 0.0f, 1.0f) *
                      (AUTO_BRIGHTNESS_MAX - AUTO_BRIGHTNESS_MIN));
}

void sampleLight() {
  uint32_t sum = 0;
  for (uint8_t i = 0; i < 8; ++i)
    sum += analogReadMilliVolts(ALS_PIN);
  const float mv = sum / 8.0f;

  smoothedMv =
      hasLightReading ? smoothedMv + (mv - smoothedMv) * alsSmoothing : mv;
  hasLightReading = true;

  const int level = levelForLight(smoothedMv);
  const bool atLimit =
      level == AUTO_BRIGHTNESS_MIN || level == AUTO_BRIGHTNESS_MAX;
  if (level != targetLevel &&
      (atLimit || abs(level - targetLevel) >= targetDeadband)) {
    targetLevel = level;
    Serial.printf("[ALS] %.0f mV -> brightness %d\n", smoothedMv, targetLevel);
  }
}

void loopAutoBrightness(unsigned long now) {
  if (!autoBrightness) {
    autoWasActive = false;
    return;
  }

  if (!autoWasActive) {
    autoWasActive = true;
    hasLightReading = false;
    targetLevel = appliedLevel = AUTO_BRIGHTNESS_MAX;
    ui.setBrightness(appliedLevel);
  }

  if (!hasLightReading || now - lastAlsSampleAt >= alsSampleIntervalMs) {
    lastAlsSampleAt = now;
    sampleLight();
  }

  if (appliedLevel != targetLevel &&
      now - lastFadeStepAt >= fadeStepIntervalMs) {
    lastFadeStepAt = now;
    appliedLevel += targetLevel > appliedLevel ? 1 : -1;
    ui.setBrightness(appliedLevel);
  }
}

// ---------- AHT30 ----------
const uint8_t ahtAddress = 0x38;
const unsigned long ahtIntervalMs = 10000;
const unsigned long ahtConversionMs = 85; // Datasheet: at least 80 ms
const uint8_t ahtMaxFailures = 3;

String temperatureLabel = "";
bool ahtStarted = false;
bool ahtConverting = false;
uint8_t ahtFailures = 0;
unsigned long ahtTriggeredAt = 0;

uint8_t ahtCrc(const uint8_t *data, uint8_t length) {
  uint8_t crc = 0xFF;
  while (length--) {
    crc ^= *data++;
    for (uint8_t bit = 0; bit < 8; ++bit)
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
  }
  return crc;
}

bool triggerAht() {
  Wire.beginTransmission(ahtAddress);
  Wire.write((uint8_t)0xAC);
  Wire.write((uint8_t)0x33);
  Wire.write((uint8_t)0x00);
  return Wire.endTransmission() == 0;
}

bool readAht(float &celsius) {
  uint8_t data[7];
  if (Wire.requestFrom(ahtAddress, (uint8_t)sizeof(data)) != sizeof(data))
    return false;
  for (uint8_t &value : data)
    value = Wire.read();

  if ((data[0] & 0x80) || ahtCrc(data, 6) != data[6]) // Busy or corrupted
    return false;

  const uint32_t raw =
      ((uint32_t)(data[3] & 0x0F) << 16) | ((uint32_t)data[4] << 8) | data[5];
  celsius = raw * 200.0f / 1048576.0f - 50.0f + TEMP_OFFSET_C;
  return true;
}

void recordAhtFailure() {
  if (ahtFailures >= ahtMaxFailures)
    return;
  if (++ahtFailures == ahtMaxFailures) {
    temperatureLabel = "";
    Serial.println("[AHT30] No valid reading; hiding temperature");
  }
}

void loopTemperature(unsigned long now) {
  if (ahtConverting) {
    if (now - ahtTriggeredAt < ahtConversionMs)
      return;
    ahtConverting = false;

    float celsius;
    if (readAht(celsius)) {
      ahtFailures = 0;
      temperatureLabel = String(celsius, 1);
    } else {
      recordAhtFailure();
    }
    return;
  }

  if (ahtStarted && now - ahtTriggeredAt < ahtIntervalMs)
    return;
  ahtStarted = true;
  ahtTriggeredAt = now;
  ahtConverting = triggerAht();
  if (!ahtConverting)
    recordAhtFailure();
}
} // namespace

void setupSensors() {
  pinMode(ALS_PIN, INPUT);
  if (!Wire.begin(I2C_SDA, I2C_SCL))
    Serial.println("[AHT30] Failed to start I2C");
}

void loopSensors() {
  const unsigned long now = millis();
  loopAutoBrightness(now);
  loopTemperature(now);
}

const String &getTemperatureLabel() { return temperatureLabel; }
