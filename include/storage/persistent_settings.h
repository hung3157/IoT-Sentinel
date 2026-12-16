#pragma once

#include <cstddef>
#include <cstdint>

#include "config.h"
#include "storage/settings_record.h"

class DeviceManager;
class Preferences;

struct SentinelSettings {
    float rssiAtOneMeterDbm = SentinelConfig::kRssiAtOneMeterDbm;
    float pathLossExponent = SentinelConfig::kPathLossExponent;
    uint32_t alertQuietPeriodMs = SentinelConfig::kAlertQuietPeriodMs;
    bool ledEnabled = true;
    CalibrationProfile calibrationProfile = CALIBRATION_DEFAULT;
};

class PersistentSettings {
public:
    PersistentSettings();

    bool begin(DeviceManager& devices);
    bool setKnown(const uint8_t mac[6], bool known,
                  DeviceManager& devices);
    bool setCalibration(float rssiAtOneMeterDbm, float pathLossExponent,
                        CalibrationProfile profile, DeviceManager& devices);
    bool setCalibrationProfile(CalibrationProfile profile,
                               DeviceManager& devices);
    bool setAlertQuietPeriod(uint32_t quietPeriodMs);
    bool setLedEnabled(bool enabled);
    bool hasPersistedSettings() const;
    const SentinelSettings& settings() const;

private:
    static const size_t kKnownMacCapacity = SentinelConfig::kMaxKnownMacs;
    uint8_t knownMacs_[kKnownMacCapacity][6];
    size_t knownCount_;
    SentinelSettings settings_;
    bool hasStoredRecord_;

    int findKnownIndex(const uint8_t mac[6]) const;
    bool persist(const SentinelSettings& settings,
                 const uint8_t knownMacs[][6], size_t knownCount,
                 bool force = false);
    bool loadLegacy(Preferences& preferences);
};
