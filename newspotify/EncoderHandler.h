#pragma once
#include <Arduino.h>

class EncoderHandler {
public:
    static void begin();
    static int16_t consumeDetents();
    static void reset();
};