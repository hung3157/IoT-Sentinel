#pragma once

#include <Arduino.h>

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
                unsigned long debounceMs =
                    SentinelConfig::kButtonDebounceMs);

    void begin();
    ButtonEvents update(unsigned long now);

private:
    struct ButtonState {
        uint8_t pin;
        bool stableState;
        bool lastReading;
        unsigned long changedAt;
    };

    bool updateButton(ButtonState& button, unsigned long now);

    ButtonState next_;
    ButtonState mode_;
    ButtonState prev_;
    ButtonState mark_;
    ButtonState filter_;
    unsigned long debounceMs_;
};
