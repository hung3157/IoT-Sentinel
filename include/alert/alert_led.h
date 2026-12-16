#pragma once

#include <cstdint>

class AlertLed {
public:
    AlertLed();

    bool update(bool alertActive, bool enabled, uint32_t now);
    bool on() const;

private:
    uint32_t lastToggleMs_;
    bool blinking_;
    bool on_;
};
