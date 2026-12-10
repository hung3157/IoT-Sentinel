#pragma once

#include <Arduino.h>

#include "config.h"

class ChannelHopper {
public:
    ChannelHopper(uint8_t firstChannel = SentinelConfig::kFirstWifiChannel,
                  uint8_t lastChannel = SentinelConfig::kLastWifiChannel,
                  unsigned long dwellTimeMs =
                      SentinelConfig::kChannelDwellTimeMs);

    bool begin(unsigned long now);
    bool update(unsigned long now);
    uint8_t currentChannel() const;

private:
    uint8_t firstChannel_;
    uint8_t lastChannel_;
    uint8_t currentChannel_;
    unsigned long dwellTimeMs_;
    unsigned long lastHopMs_;
    bool initialized_;
};
