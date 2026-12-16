#include "ui/button_input.h"

#include "core/time_utils.h"

namespace {

volatile bool nextPressPending = false;
volatile bool modePressPending = false;
volatile bool prevPressPending = false;
volatile bool markPressPending = false;
volatile bool filterPressPending = false;

void IRAM_ATTR onNextFalling() {
    nextPressPending = true;
}

void IRAM_ATTR onModeFalling() {
    modePressPending = true;
}

void IRAM_ATTR onPrevFalling() {
    prevPressPending = true;
}

void IRAM_ATTR onMarkFalling() {
    markPressPending = true;
}

void IRAM_ATTR onFilterFalling() {
    filterPressPending = true;
}

}

ButtonInput::ButtonInput(uint8_t nextPin, uint8_t modePin,
                         uint8_t prevPin, uint8_t markPin, uint8_t filterPin,
                         uint32_t debounceMs)
    : next_{nextPin, 0, false},
      mode_{modePin, 0, false},
      prev_{prevPin, 0, false},
      mark_{markPin, 0, false},
      filter_{filterPin, 0, false},
      debounceMs_(debounceMs) {}

void ButtonInput::begin() {
    pinMode(next_.pin, INPUT_PULLUP);
    pinMode(mode_.pin, INPUT_PULLUP);
    pinMode(prev_.pin, INPUT_PULLUP);
    pinMode(mark_.pin, INPUT_PULLUP);
    pinMode(filter_.pin, INPUT_PULLUP);

    noInterrupts();
    nextPressPending = false;
    modePressPending = false;
    prevPressPending = false;
    markPressPending = false;
    filterPressPending = false;
    interrupts();

    attachInterrupt(digitalPinToInterrupt(next_.pin),
                    onNextFalling, FALLING);
    attachInterrupt(digitalPinToInterrupt(mode_.pin),
                    onModeFalling, FALLING);
    attachInterrupt(digitalPinToInterrupt(prev_.pin),
                    onPrevFalling, FALLING);
    attachInterrupt(digitalPinToInterrupt(mark_.pin),
                    onMarkFalling, FALLING);
    attachInterrupt(digitalPinToInterrupt(filter_.pin),
                    onFilterFalling, FALLING);
}

ButtonEvents ButtonInput::update(uint32_t now) {
    noInterrupts();
    const bool nextPending = nextPressPending;
    const bool modePending = modePressPending;
    const bool prevPending = prevPressPending;
    const bool markPending = markPressPending;
    const bool filterPending = filterPressPending;
    nextPressPending = false;
    modePressPending = false;
    prevPressPending = false;
    markPressPending = false;
    filterPressPending = false;
    interrupts();

    ButtonEvents events{};
    events.nextPressed = updateButton(next_, nextPending, now);
    events.modePressed = updateButton(mode_, modePending, now);
    events.prevPressed = updateButton(prev_, prevPending, now);
    events.markPressed = updateButton(mark_, markPending, now);
    events.filterPressed = updateButton(filter_, filterPending, now);
    return events;
}

bool ButtonInput::updateButton(ButtonState& button, bool pending,
                               uint32_t now) {
    uint32_t elapsed = 0;
    if (!pending ||
        (button.hasPressed &&
         (!SentinelTime::elapsed(now, button.lastPressedAt, elapsed) ||
          elapsed < debounceMs_))) {
        return false;
    }

    button.lastPressedAt = now;
    button.hasPressed = true;
    return true;
}
