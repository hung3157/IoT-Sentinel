#pragma once

#include <Arduino.h>
#include <cstdint>

#include "config.h"

struct ButtonEvents {
    bool nextPressed;
    bool modePressed;
    bool prevPressed;
    bool markPressed;
    bool filterPressed;
};

class ButtonInput {
public:
    ButtonInput(uint8_t nextPin, uint8_t modePin,
                uint8_t prevPin, uint8_t markPin, uint8_t filterPin,
                uint32_t debounceMs =
                    SentinelConfig::kButtonDebounceMs);

    void begin();
    ButtonEvents update(uint32_t now);

private:
    struct ButtonState {
        uint8_t pin;
        uint32_t lastPressedAt;
        bool hasPressed;
    };

    bool updateButton(ButtonState& button, bool pending, uint32_t now);

    ButtonState next_;
    ButtonState mode_;
    ButtonState prev_;
    ButtonState mark_;
    ButtonState filter_;
    uint32_t debounceMs_;
};
