#include "storage/persistent_settings.h"

#include <Preferences.h>
#include <cmath>
#include <cstring>

#include "tracking/device_manager.h"

namespace {

bool sameSettings(const SentinelSettings& left,
                  const SentinelSettings& right) {
    return left.rssiAtOneMeterDbm == right.rssiAtOneMeterDbm &&
           left.pathLossExponent == right.pathLossExponent &&
           left.alertQuietPeriodMs == right.alertQuietPeriodMs &&
           left.ledEnabled == right.ledEnabled &&
           left.calibrationProfile == right.calibrationProfile;
}

bool sameMacList(const uint8_t left[][6], size_t leftCount,
                 const uint8_t right[][6], size_t rightCount) {
    return leftCount == rightCount &&
           (leftCount == 0 ||
            std::memcmp(left, right, leftCount * 6) == 0);
}

}

PersistentSettings::PersistentSettings()
    : knownCount_(0), hasStoredRecord_(false) {
    std::memset(knownMacs_, 0, sizeof(knownMacs_));
}

bool PersistentSettings::begin(DeviceManager& devices) {
    Preferences preferences;
    if (!preferences.begin("iot-sentinel", false)) {
        return false;
    }

    bool needsMigration = false;
    bool cleanedRecord = false;
    if (preferences.isKey("state")) {
        PersistedSettingsRecord record{};
        const bool validBlob =
            preferences.getType("state") == PT_BLOB &&
            preferences.getBytesLength("state") == sizeof(record) &&
            preferences.getBytes("state", &record, sizeof(record)) ==
                sizeof(record) &&
            PersistentSettingsRecord::isValid(record);
        if (validBlob) {
            settings_.rssiAtOneMeterDbm = record.rssiAtOneMeterDbm;
            settings_.pathLossExponent = record.pathLossExponent;
            settings_.alertQuietPeriodMs = record.alertQuietPeriodMs;
            settings_.ledEnabled = record.ledEnabled != 0;
            settings_.calibrationProfile =
                static_cast<CalibrationProfile>(record.calibrationProfile);

            uint8_t sanitized[kKnownMacCapacity][6] = {};
            knownCount_ = PersistentSettingsRecord::sanitizeKnownMacs(
                record.knownMacs, record.knownCount, sanitized,
                kKnownMacCapacity);
            cleanedRecord = knownCount_ != record.knownCount ||
                std::memcmp(sanitized, record.knownMacs,
                            sizeof(sanitized)) != 0;
            std::memcpy(knownMacs_, sanitized, sizeof(knownMacs_));
            hasStoredRecord_ = true;
        } else {
            Serial.println(
                "Stored settings invalid; checking legacy settings and using defaults");
            needsMigration = loadLegacy(preferences);
        }
    } else {
        needsMigration = loadLegacy(preferences);
    }
    preferences.end();

    if (!devices.configureDistance(settings_.rssiAtOneMeterDbm,
                                   settings_.pathLossExponent)) {
        Serial.println("Stored calibration invalid; using configured defaults");
        settings_.rssiAtOneMeterDbm = SentinelConfig::kRssiAtOneMeterDbm;
        settings_.pathLossExponent = SentinelConfig::kPathLossExponent;
        settings_.calibrationProfile = CALIBRATION_DEFAULT;
        devices.configureDistance(settings_.rssiAtOneMeterDbm,
                                  settings_.pathLossExponent);
        cleanedRecord = hasStoredRecord_;
    }

    for (size_t i = 0; i < knownCount_; ++i) {
        if (!devices.setKnown(knownMacs_[i], true)) {
            Serial.println("Unable to load a KNOWN MAC into device manager");
            return false;
        }
    }

    if (needsMigration || cleanedRecord) {
        if (!persist(settings_, knownMacs_, knownCount_, true)) {
            Serial.println("Unable to migrate or clean stored settings");
        } else {
            hasStoredRecord_ = true;
        }
    }
    return true;
}

bool PersistentSettings::setKnown(const uint8_t mac[6], bool known,
                                  DeviceManager& devices) {
    if (!PersistentSettingsRecord::validMac(mac)) {
        return false;
    }

    const int existingIndex = findKnownIndex(mac);
    const bool wasKnown = existingIndex >= 0;
    if (!devices.setKnown(mac, known)) {
        return false;
    }
    if (wasKnown == known) {
        return true;
    }

    uint8_t candidateMacs[kKnownMacCapacity][6] = {};
    std::memcpy(candidateMacs, knownMacs_, sizeof(candidateMacs));
    size_t candidateCount = knownCount_;
    if (known) {
        if (candidateCount >= kKnownMacCapacity) {
            devices.setKnown(mac, wasKnown);
            return false;
        }
        std::memcpy(candidateMacs[candidateCount++], mac, 6);
    } else {
        for (size_t i = static_cast<size_t>(existingIndex);
             i + 1 < candidateCount; ++i) {
            std::memcpy(candidateMacs[i], candidateMacs[i + 1], 6);
        }
        --candidateCount;
        std::memset(candidateMacs[candidateCount], 0, 6);
    }

    if (!persist(settings_, candidateMacs, candidateCount)) {
        devices.setKnown(mac, wasKnown);
        return false;
    }

    std::memcpy(knownMacs_, candidateMacs, sizeof(knownMacs_));
    knownCount_ = candidateCount;
    hasStoredRecord_ = true;
    return true;
}

bool PersistentSettings::setCalibration(
    float rssiAtOneMeterDbm, float pathLossExponent,
    CalibrationProfile profile, DeviceManager& devices) {
    if (!std::isfinite(rssiAtOneMeterDbm) ||
        !std::isfinite(pathLossExponent) ||
        !PersistentSettingsRecord::validCalibration(
            rssiAtOneMeterDbm, pathLossExponent) ||
        profile > CALIBRATION_INDOOR) {
        return false;
    }

    SentinelSettings candidate = settings_;
    candidate.rssiAtOneMeterDbm = rssiAtOneMeterDbm;
    candidate.pathLossExponent = pathLossExponent;
    candidate.calibrationProfile = profile;
    if (!devices.configureDistance(candidate.rssiAtOneMeterDbm,
                                   candidate.pathLossExponent)) {
        return false;
    }
    if (!persist(candidate, knownMacs_, knownCount_)) {
        devices.configureDistance(settings_.rssiAtOneMeterDbm,
                                  settings_.pathLossExponent);
        return false;
    }

    settings_ = candidate;
    hasStoredRecord_ = true;
    return true;
}

bool PersistentSettings::setCalibrationProfile(
    CalibrationProfile profile, DeviceManager& devices) {
    if (profile == CALIBRATION_DEFAULT) {
        return setCalibration(SentinelConfig::kRssiAtOneMeterDbm,
                              SentinelConfig::kPathLossExponent,
                              CALIBRATION_DEFAULT, devices);
    }
    if (profile == CALIBRATION_INDOOR) {
        return setCalibration(SentinelConfig::kIndoorRssiAtOneMeterDbm,
                              SentinelConfig::kIndoorPathLossExponent,
                              CALIBRATION_INDOOR, devices);
    }
    return false;
}

bool PersistentSettings::setAlertQuietPeriod(uint32_t quietPeriodMs) {
    SentinelSettings candidate = settings_;
    candidate.alertQuietPeriodMs = quietPeriodMs;
    if (!persist(candidate, knownMacs_, knownCount_)) {
        return false;
    }
    settings_ = candidate;
    hasStoredRecord_ = true;
    return true;
}

bool PersistentSettings::setLedEnabled(bool enabled) {
    SentinelSettings candidate = settings_;
    candidate.ledEnabled = enabled;
    if (!persist(candidate, knownMacs_, knownCount_)) {
        return false;
    }
    settings_ = candidate;
    hasStoredRecord_ = true;
    return true;
}

bool PersistentSettings::hasPersistedSettings() const {
    return hasStoredRecord_;
}

const SentinelSettings& PersistentSettings::settings() const {
    return settings_;
}

int PersistentSettings::findKnownIndex(const uint8_t mac[6]) const {
    for (size_t i = 0; i < knownCount_; ++i) {
        if (std::memcmp(knownMacs_[i], mac, 6) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool PersistentSettings::persist(const SentinelSettings& settings,
                                 const uint8_t knownMacs[][6],
                                 size_t knownCount, bool force) {
    if (knownCount > kKnownMacCapacity) {
        return false;
    }
    if (!force && sameSettings(settings_, settings) &&
        sameMacList(knownMacs_, knownCount_, knownMacs, knownCount)) {
        return true;
    }

    PersistedSettingsRecord record{};
    record.calibrationProfile =
        static_cast<uint8_t>(settings.calibrationProfile);
    record.ledEnabled = settings.ledEnabled ? 1 : 0;
    record.rssiAtOneMeterDbm = settings.rssiAtOneMeterDbm;
    record.pathLossExponent = settings.pathLossExponent;
    record.alertQuietPeriodMs = settings.alertQuietPeriodMs;
    record.knownCount = static_cast<uint8_t>(knownCount);
    if (knownCount > 0) {
        std::memcpy(record.knownMacs, knownMacs, knownCount * 6);
    }
    PersistentSettingsRecord::seal(record);

    Preferences preferences;
    if (!preferences.begin("iot-sentinel", false)) {
        return false;
    }
    const size_t written =
        preferences.putBytes("state", &record, sizeof(record));
    preferences.end();
    return written == sizeof(record);
}

bool PersistentSettings::loadLegacy(Preferences& preferences) {
    bool foundLegacy = false;
    if (preferences.isKey("rssi1m")) {
        foundLegacy = true;
        float value = settings_.rssiAtOneMeterDbm;
        if (preferences.getType("rssi1m") == PT_BLOB &&
            preferences.getBytesLength("rssi1m") == sizeof(value) &&
            preferences.getBytes("rssi1m", &value, sizeof(value)) ==
                sizeof(value) &&
            std::isfinite(value) &&
            value >= SentinelConfig::kMinimumCalibrationRssiDbm &&
            value < SentinelConfig::kMaximumCalibrationRssiDbm) {
            settings_.rssiAtOneMeterDbm = value;
        } else {
            Serial.println("Ignoring invalid legacy RSSI reference");
        }
    }
    if (preferences.isKey("ple")) {
        foundLegacy = true;
        float value = settings_.pathLossExponent;
        if (preferences.getType("ple") == PT_BLOB &&
            preferences.getBytesLength("ple") == sizeof(value) &&
            preferences.getBytes("ple", &value, sizeof(value)) ==
                sizeof(value) &&
            std::isfinite(value) &&
            value >= SentinelConfig::kMinimumPathLossExponent &&
            value <= SentinelConfig::kMaximumPathLossExponent) {
            settings_.pathLossExponent = value;
        } else {
            Serial.println("Ignoring invalid legacy path-loss exponent");
        }
    }
    if (preferences.isKey("quietMs")) {
        foundLegacy = true;
        if (preferences.getType("quietMs") == PT_U32) {
            settings_.alertQuietPeriodMs =
                preferences.getULong("quietMs",
                                     settings_.alertQuietPeriodMs);
        } else {
            Serial.println("Ignoring invalid legacy alert quiet period");
        }
    }
    if (preferences.isKey("ledEnabled")) {
        foundLegacy = true;
        if (preferences.getType("ledEnabled") == PT_U8) {
            const uint8_t enabled = preferences.getUChar("ledEnabled", 1);
            if (enabled <= 1) {
                settings_.ledEnabled = enabled != 0;
            } else {
                Serial.println("Ignoring invalid legacy LED setting");
            }
        } else {
            Serial.println("Ignoring invalid legacy LED setting");
        }
    }

    if (preferences.isKey("known")) {
        foundLegacy = true;
        const size_t length = preferences.getBytesLength("known");
        uint8_t legacyMacs[kKnownMacCapacity][6] = {};
        if (preferences.getType("known") == PT_BLOB &&
            length <= sizeof(legacyMacs) && length % 6 == 0 &&
            (length == 0 ||
             preferences.getBytes("known", legacyMacs, length) == length)) {
            uint8_t sanitized[kKnownMacCapacity][6] = {};
            knownCount_ = PersistentSettingsRecord::sanitizeKnownMacs(
                legacyMacs, length / 6, sanitized, kKnownMacCapacity);
            std::memcpy(knownMacs_, sanitized, sizeof(knownMacs_));
        } else {
            Serial.println("Ignoring malformed legacy KNOWN list");
        }
    }

    settings_.calibrationProfile =
        settings_.rssiAtOneMeterDbm == SentinelConfig::kRssiAtOneMeterDbm &&
                settings_.pathLossExponent == SentinelConfig::kPathLossExponent
            ? CALIBRATION_DEFAULT
            : CALIBRATION_CUSTOM;
    return foundLegacy;
}
