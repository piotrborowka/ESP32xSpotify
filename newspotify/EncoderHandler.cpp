#include "EncoderHandler.h"
#include "Globals.h"
#include <driver/gpio.h>

static portMUX_TYPE s_encMux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint8_t s_prevState = 0b11;
static volatile int8_t  s_subSteps  = 0;
static volatile int16_t s_detents   = 0;

// 16-state Gray-code quadrature transition table: index = (prevState << 2) | currState
DRAM_ATTR static const int8_t ENC_TRANSITION_TABLE[16] = {
     0, // 00 -> 00 (no change)
    +1, // 00 -> 01 (CW)
    -1, // 00 -> 10 (CCW)
     0, // 00 -> 11 (invalid / bounce)
    -1, // 01 -> 00 (CCW)
     0, // 01 -> 01 (no change)
     0, // 01 -> 10 (invalid / bounce)
    +1, // 01 -> 11 (CW)
    +1, // 10 -> 00 (CW)
     0, // 10 -> 01 (invalid / bounce)
     0, // 10 -> 10 (no change)
    -1, // 10 -> 11 (CCW)
     0, // 11 -> 00 (invalid / bounce)
    -1, // 11 -> 01 (CCW)
    +1, // 11 -> 10 (CW)
     0  // 11 -> 11 (no change)
};

static void IRAM_ATTR encoderISR() {
    portENTER_CRITICAL_ISR(&s_encMux);

    uint8_t clk = (uint8_t)gpio_get_level((gpio_num_t)ENC_CLK);
    uint8_t dt  = (uint8_t)gpio_get_level((gpio_num_t)ENC_DT);
    uint8_t currState = (clk << 1) | dt;

    uint8_t idx = (s_prevState << 2) | currState;
    int8_t delta = ENC_TRANSITION_TABLE[idx];
    uint8_t changedBits = s_prevState ^ currState;
    s_prevState = currState;

    if (changedBits == 0b11) {
        s_subSteps = 0;
    } else if (changedBits != 0) {
        s_subSteps = s_subSteps + delta;
        if (s_subSteps >= ENC_STEPS_PER_DETENT) {
            s_detents = s_detents + ENC_DIR_SIGN;
            s_subSteps = s_subSteps - ENC_STEPS_PER_DETENT;
        } else if (s_subSteps <= -ENC_STEPS_PER_DETENT) {
            s_detents = s_detents - ENC_DIR_SIGN;
            s_subSteps = s_subSteps + ENC_STEPS_PER_DETENT;
        }
    }

    portEXIT_CRITICAL_ISR(&s_encMux);
}

void EncoderHandler::begin() {
    pinMode(ENC_CLK, INPUT_PULLUP);
    pinMode(ENC_DT,  INPUT_PULLUP);
    pinMode(ENC_SW,  INPUT_PULLUP);

    uint8_t clk = (uint8_t)gpio_get_level((gpio_num_t)ENC_CLK);
    uint8_t dt  = (uint8_t)gpio_get_level((gpio_num_t)ENC_DT);
    s_prevState = (clk << 1) | dt;
    s_subSteps  = 0;
    s_detents   = 0;

    attachInterrupt(digitalPinToInterrupt(ENC_CLK), encoderISR, CHANGE);
    attachInterrupt(digitalPinToInterrupt(ENC_DT),  encoderISR, CHANGE);
}

int16_t EncoderHandler::consumeDetents() {
    portENTER_CRITICAL(&s_encMux);
    int16_t steps = s_detents;
    s_detents = 0;
    portEXIT_CRITICAL(&s_encMux);
    return steps;
}

void EncoderHandler::reset() {
    portENTER_CRITICAL(&s_encMux);
    s_detents  = 0;
    portEXIT_CRITICAL(&s_encMux);
}