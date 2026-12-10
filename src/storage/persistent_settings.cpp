#include "storage/persistent_settings.h"

#include <Preferences.h>
#include <cstring>

#include "tracking/device_manager.h"

PersistentSettings::PersistentSettings() : knownCount_(0) {
    std::memset(knownMacs_, 0, sizeof(knownMacs_));
}

bool PersistentSettings::begin(DeviceManager& devices) {
    Preferences preferences;
    if (!preferences.begin("iot-sentinel", false)) {
        return false;
    }

    settings_.rssiAtOneMeterDbm =
        preferences.getFloat("rssi1m", settings_.rssiAtOneMeterDbm);
    settings_.pathLossExponent =
        preferences.getFloat("ple", settings_.pathLossExponent);
    settings_.alertQuietPeriodMs =
        preferences.getULong("quietMs", settings_.alertQuietPeriodMs);
    settings_.ledEnabled =
        preferences.getBool("ledEnabled", settings_.ledEnabled);

    const size_t storedLength = preferences.getBytesLength("known");
    if (storedLength > 0 &&
        storedLength <= sizeof(knownMacs_) &&
        storedLength % 6 == 0) {
        knownCount_ = storedLength / 6;
        preferences.getBytes("known", knownMacs_, storedLength);
        for (size_t i = 0; i < knownCount_; ++i) {
            devices.setKnown(knownMacs_[i], true);
        }
    }
    preferences.end();

    if (!devices.configureDistance(settings_.rssiAtOneMeterDbm,
                                   settings_.pathLossExponent)) {
        settings_.rssiAtOneMeterDbm = -50.0f;
        settings_.pathLossExponent = 2.0f;
        devices.configureDistance(settings_.rssiAtOneMeterDbm,
                                  settings_.pathLossExponent);
    }
    return true;
}

bool PersistentSettings::save(DeviceManager& devices) {
    if (!devices.configureDistance(settings_.rssiAtOneMeterDbm,
                                   settings_.pathLossExponent)) {
        return false;
    }

    Preferences preferences;
    if (!preferences.begin("iot-sentinel", false)) {
        return false;
    }
    preferences.putFloat("rssi1m", settings_.rssiAtOneMeterDbm);
    preferences.putFloat("ple", settings_.pathLossExponent);
    preferences.putULong("quietMs", settings_.alertQuietPeriodMs);
    preferences.putBool("ledEnabled", settings_.ledEnabled);
    preferences.end();
    return saveKnown();
}

bool PersistentSettings::setKnown(const uint8_t mac[6], bool known,
                                  DeviceManager& devices) {
    const Device* existing = devices.findByMac(mac);
    const bool previousKnown =
        existing != nullptr ? existing->known : false;
    const int index = findKnownIndex(mac);
    if (known) {
        if (index < 0) {
            if (knownCount_ >= kKnownMacCapacity) {
                return false;
            }
            std::memcpy(knownMacs_[knownCount_++], mac, 6);
        }
    } else if (index >= 0) {
        for (size_t i = (size_t)index; i + 1 < knownCount_; ++i) {
            std::memcpy(knownMacs_[i], knownMacs_[i + 1], 6);
        }
        --knownCount_;
        std::memset(knownMacs_[knownCount_], 0, 6);
    }
    if (!saveKnown()) {
        if (known) {
            if (index < 0 && knownCount_ > 0) {
                --knownCount_;
                std::memset(knownMacs_[knownCount_], 0, 6);
            }
        } else if (index >= 0) {
            for (size_t i = knownCount_; i > (size_t)index; --i) {
                std::memcpy(knownMacs_[i], knownMacs_[i - 1], 6);
            }
            std::memcpy(knownMacs_[index], mac, 6);
            ++knownCount_;
        }
        devices.setKnown(mac, previousKnown);
        return false;
    }
    return devices.setKnown(mac, known);
}

SentinelSettings& PersistentSettings::settings() {
    return settings_;
}

const SentinelSettings& PersistentSettings::settings() const {
    return settings_;
}

int PersistentSettings::findKnownIndex(const uint8_t mac[6]) const {
    for (size_t i = 0; i < knownCount_; ++i) {
        if (std::memcmp(knownMacs_[i], mac, 6) == 0) {
            return (int)i;
        }
    }
    return -1;
}

bool PersistentSettings::saveKnown() {
    Preferences preferences;
    if (!preferences.begin("iot-sentinel", false)) {
        return false;
    }
    const bool saved =
        preferences.putBytes("known", knownMacs_,
                             knownCount_ * 6) == knownCount_ * 6;
    preferences.end();
    return saved;
}
