#pragma once

#include <Arduino.h>
#include <cstdint>

#include "config.h"

class ChannelHopper {
public:
    ChannelHopper(uint8_t firstChannel = SentinelConfig::kFirstWifiChannel,
                  uint8_t lastChannel = SentinelConfig::kLastWifiChannel,
                  uint32_t dwellTimeMs =
                      SentinelConfig::kChannelDwellTimeMs);

    bool begin(uint32_t now);
    bool update(uint32_t now);
    uint8_t currentChannel() const;
    bool takeSkippedChannelStatus(uint16_t& mask);

private:
    uint8_t firstChannel_;
    uint8_t lastChannel_;
    uint8_t currentChannel_;
    uint32_t dwellTimeMs_;
    uint32_t lastHopMs_;
    uint16_t skippedChannels_;
    uint16_t pendingSkippedChannels_;
    bool initialized_;
};
