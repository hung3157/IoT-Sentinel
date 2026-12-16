#include "wifi/channel_hopper.h"

#include <esp_wifi.h>

#include "core/time_utils.h"

ChannelHopper::ChannelHopper(uint8_t firstChannel, uint8_t lastChannel,
                             uint32_t dwellTimeMs)
    : firstChannel_(firstChannel),
      lastChannel_(lastChannel),
      currentChannel_(firstChannel),
      dwellTimeMs_(dwellTimeMs),
      lastHopMs_(0),
      skippedChannels_(0),
      pendingSkippedChannels_(0),
      initialized_(false) {}

bool ChannelHopper::begin(uint32_t now) {
    if (firstChannel_ < SentinelConfig::kFirstWifiChannel ||
        lastChannel_ > SentinelConfig::kLastWifiChannel ||
        firstChannel_ > lastChannel_ || dwellTimeMs_ == 0) {
        Serial.println("Invalid channel hopper configuration");
        return false;
    }

    skippedChannels_ = 0;
    for (uint8_t channel = firstChannel_; channel <= lastChannel_; ++channel) {
        const esp_err_t result =
            esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
        if (result == ESP_OK) {
            currentChannel_ = channel;
            lastHopMs_ = now;
            initialized_ = true;
            Serial.printf("Using Wi-Fi channel %u\n", currentChannel_);
            return true;
        }
        skippedChannels_ |= static_cast<uint16_t>(1U << channel);
        Serial.printf("Skipping unsupported Wi-Fi channel %u (%d)\n",
                      channel, result);
    }

    Serial.println("No supported Wi-Fi channel in configured range");
    initialized_ = false;
    return false;
}

bool ChannelHopper::update(uint32_t now) {
    if (!initialized_ ||
        !SentinelTime::hasElapsed(now, lastHopMs_, dwellTimeMs_)) {
        return false;
    }

    const uint8_t range = lastChannel_ - firstChannel_ + 1;
    for (uint8_t step = 1; step <= range; ++step) {
        const uint8_t offset =
            static_cast<uint8_t>((currentChannel_ - firstChannel_ + step) %
                                 range);
        const uint8_t nextChannel = firstChannel_ + offset;
        if (nextChannel == currentChannel_ ||
            (skippedChannels_ & (1U << nextChannel)) != 0) {
            continue;
        }

        const esp_err_t result =
            esp_wifi_set_channel(nextChannel, WIFI_SECOND_CHAN_NONE);
        if (result == ESP_OK) {
            currentChannel_ = nextChannel;
            lastHopMs_ = now;
            return true;
        }

        skippedChannels_ |= static_cast<uint16_t>(1U << nextChannel);
        pendingSkippedChannels_ |=
            static_cast<uint16_t>(1U << nextChannel);
    }

    initialized_ = false;
    return false;
}

uint8_t ChannelHopper::currentChannel() const {
    return currentChannel_;
}

bool ChannelHopper::takeSkippedChannelStatus(uint16_t& mask) {
    if (pendingSkippedChannels_ == 0) {
        return false;
    }
    mask = pendingSkippedChannels_;
    pendingSkippedChannels_ = 0;
    return true;
}
