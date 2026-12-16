#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "config.h"

enum CalibrationProfile : uint8_t {
    CALIBRATION_CUSTOM = 0,
    CALIBRATION_DEFAULT = 1,
    CALIBRATION_INDOOR = 2
};

struct PersistedSettingsRecord {
    uint32_t magic;
    uint16_t version;
    uint8_t calibrationProfile;
    uint8_t ledEnabled;
    float rssiAtOneMeterDbm;
    float pathLossExponent;
    uint32_t alertQuietPeriodMs;
    uint8_t knownCount;
    uint8_t reserved[3];
    uint8_t knownMacs[SentinelConfig::kMaxKnownMacs][6];
    uint32_t checksum;
};

namespace PersistentSettingsRecord {

constexpr uint32_t kMagic = 0x49545331U;
constexpr uint16_t kVersion = 1;

inline bool validCalibration(float rssiAtOneMeterDbm,
                             float pathLossExponent) {
    return rssiAtOneMeterDbm >=
               SentinelConfig::kMinimumCalibrationRssiDbm &&
           rssiAtOneMeterDbm <
               SentinelConfig::kMaximumCalibrationRssiDbm &&
           pathLossExponent >= SentinelConfig::kMinimumPathLossExponent &&
           pathLossExponent <= SentinelConfig::kMaximumPathLossExponent;
}

inline bool validMac(const uint8_t mac[6]) {
    if (mac == nullptr || (mac[0] & 0x01U) != 0) {
        return false;
    }
    for (size_t i = 0; i < 6; ++i) {
        if (mac[i] != 0) {
            return true;
        }
    }
    return false;
}

inline uint32_t checksum(const PersistedSettingsRecord& record) {
    const uint8_t* bytes =
        reinterpret_cast<const uint8_t*>(&record);
    uint32_t value = 2166136261U;
    for (size_t i = 0; i < offsetof(PersistedSettingsRecord, checksum); ++i) {
        value = (value ^ bytes[i]) * 16777619U;
    }
    return value;
}

inline void seal(PersistedSettingsRecord& record) {
    record.magic = kMagic;
    record.version = kVersion;
    record.checksum = checksum(record);
}

inline bool isValid(const PersistedSettingsRecord& record) {
    return record.magic == kMagic && record.version == kVersion &&
           record.calibrationProfile <= CALIBRATION_INDOOR &&
           record.ledEnabled <= 1 &&
           record.knownCount <= SentinelConfig::kMaxKnownMacs &&
           validCalibration(record.rssiAtOneMeterDbm,
                            record.pathLossExponent) &&
           record.checksum == checksum(record);
}

inline size_t sanitizeKnownMacs(const uint8_t input[][6], size_t count,
                                uint8_t output[][6], size_t capacity) {
    if (input == nullptr || output == nullptr) {
        return 0;
    }

    size_t outputCount = 0;
    for (size_t i = 0;
         i < count && outputCount < capacity &&
         outputCount < SentinelConfig::kMaxKnownMacs;
         ++i) {
        if (!validMac(input[i])) {
            continue;
        }
        bool duplicate = false;
        for (size_t j = 0; j < outputCount; ++j) {
            if (std::memcmp(output[j], input[i], 6) == 0) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            std::memcpy(output[outputCount++], input[i], 6);
        }
    }
    return outputCount;
}

}
