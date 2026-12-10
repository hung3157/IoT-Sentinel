#pragma once

#include <cstddef>
#include <cstdint>

class DeviceManager;

struct SentinelSettings {
    float rssiAtOneMeterDbm = -50.0f;
    float pathLossExponent = 2.0f;
    unsigned long alertQuietPeriodMs = 60000;
    bool ledEnabled = true;
};

class PersistentSettings {
public:
    PersistentSettings();

    bool begin(DeviceManager& devices);
    bool save(DeviceManager& devices);
    bool setKnown(const uint8_t mac[6], bool known,
                  DeviceManager& devices);
    SentinelSettings& settings();
    const SentinelSettings& settings() const;

private:
    static const size_t kKnownMacCapacity = 32;
    uint8_t knownMacs_[kKnownMacCapacity][6];
    size_t knownCount_;
    SentinelSettings settings_;

    int findKnownIndex(const uint8_t mac[6]) const;
    bool saveKnown();
};
