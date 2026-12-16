#include "alert/alert_led.h"

#include "config.h"
#include "core/time_utils.h"

AlertLed::AlertLed()
    : lastToggleMs_(0), blinking_(false), on_(false) {}

bool AlertLed::update(bool alertActive, bool enabled, uint32_t now) {
    if (!alertActive || !enabled) {
        blinking_ = false;
        on_ = false;
        return on_;
    }

    if (!blinking_) {
        blinking_ = true;
        lastToggleMs_ = now;
        on_ = true;
        return on_;
    }

    if (SentinelTime::hasElapsed(now, lastToggleMs_,
                                 SentinelConfig::kAlertLedBlinkMs)) {
        on_ = !on_;
        lastToggleMs_ = now;
    }
    return on_;
}

bool AlertLed::on() const {
    return on_;
}
