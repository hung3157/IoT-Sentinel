#include "tracking/device_manager.h"

#include <climits>
#include <cstring>

DeviceManager::DeviceManager(unsigned long timeoutMs)
    : deviceCount_(0), knownCount_(0), timeoutMs_(timeoutMs) {
    for (size_t i = 0; i < kMaxDevices; ++i) {
        devices_[i] = Device{};
        rssiFilters_[i].reset();
        std::memset(knownMacs_[i], 0, sizeof(knownMacs_[i]));
    }
}

bool DeviceManager::update(const RadioObservation& observation) {
    if (!isTrackableMac(observation.mac)) {
        return false;
    }

    int index = findIndex(observation.mac);
    if (index < 0) {
        if (deviceCount_ == kMaxDevices) {
            index = findEvictionIndex(observation.timestamp);
            removeAt((size_t)index);
        }
        index = (int)deviceCount_;
        deviceCount_++;
        devices_[index] = Device{};
        std::memcpy(devices_[index].mac, observation.mac,
                    sizeof(devices_[index].mac));
        devices_[index].firstSeen = observation.timestamp;
        devices_[index].known = isKnown(observation.mac);
        rssiFilters_[index].reset();
    }

    Device& device = devices_[index];
    const unsigned long previousLastSeen = device.lastSeen;
    device.rawRSSI = observation.rssi;
    device.filteredRSSI = rssiFilters_[index].addSample((float)observation.rssi);
    device.channel = observation.channel;
    device.lastFrameType = observation.frameType;
    device.frameSubtype = observation.frameSubtype;
    device.lastSeen = observation.timestamp;
    if (device.seenCount < ULONG_MAX) {
        ++device.seenCount;
    }

    const float trendChange = rssiFilters_[index].trendChange();
    if (trendChange >= SentinelConfig::kApproachingTrendThresholdDb) {
        device.rssiTrend = RSSI_APPROACHING;
    } else if (trendChange <= -SentinelConfig::kApproachingTrendThresholdDb) {
        device.rssiTrend = RSSI_MOVING_AWAY;
    } else {
        device.rssiTrend = RSSI_STABLE;
    }

    if (observation.frameType != FRAME_UNKNOWN) {
        if (device.packetCount < UINT32_MAX) {
            ++device.packetCount;
        }
        switch (observation.frameType) {
            case FRAME_MANAGEMENT:
                if (device.managementFrameCount < UINT32_MAX) {
                    ++device.managementFrameCount;
                }
                if (observation.frameSubtype == 8 &&
                    device.beaconCount < UINT32_MAX) {
                    ++device.beaconCount;
                } else if (observation.frameSubtype == 4 &&
                           device.probeRequestCount < UINT32_MAX) {
                    ++device.probeRequestCount;
                } else if (observation.frameSubtype == 5 &&
                           device.probeResponseCount < UINT32_MAX) {
                    ++device.probeResponseCount;
                }
                break;
            case FRAME_CONTROL:
                if (device.controlFrameCount < UINT32_MAX) {
                    ++device.controlFrameCount;
                }
                break;
            case FRAME_DATA:
                if (device.dataFrameCount < UINT32_MAX) {
                    ++device.dataFrameCount;
                }
                break;
            case FRAME_UNKNOWN:
                break;
        }

        const bool timestampWentBackwards =
            observation.timestamp < device.activityWindowStarted;
        const bool windowElapsed =
            !timestampWentBackwards &&
            observation.timestamp - device.activityWindowStarted >=
                SentinelConfig::kActivityWindowMs;
        if (device.activityWindowCount == 0 || timestampWentBackwards ||
            windowElapsed) {
            const bool activityContinued =
                device.activityWindowCount > 0 &&
                observation.timestamp >= previousLastSeen &&
                observation.timestamp - previousLastSeen <=
                    SentinelConfig::kActivityStaleMs;
            device.activityWindowStarted = observation.timestamp;
            device.activityWindowCount = 0;
            if (!activityContinued) {
                device.packetsPerMinute = 0;
            }
        }
        if (device.activityWindowCount < UINT16_MAX) {
            ++device.activityWindowCount;
        }
        const unsigned long elapsed =
            observation.timestamp - device.activityWindowStarted;
        if (elapsed >= SentinelConfig::kActivityWarmupMs) {
            unsigned long rate =
                ((unsigned long)device.activityWindowCount *
                 SentinelConfig::kActivityWindowMs) /
                elapsed;
            if (rate > UINT16_MAX) {
                rate = UINT16_MAX;
            }
            device.packetsPerMinute = (uint16_t)rate;
        }
    }

    if (observation.hasSSID && observation.ssid[0] != '\0') {
        std::strncpy(device.ssid, observation.ssid, sizeof(device.ssid) - 1);
        device.ssid[sizeof(device.ssid) - 1] = '\0';
        device.hasSSID = true;
    }

    device.hasDistanceEstimate = distanceEstimator_.estimateMeters(
        device.filteredRSSI, device.distanceMeters);
    return true;
}

void DeviceManager::expire(unsigned long now) {
    size_t index = 0;
    while (index < deviceCount_) {
        if ((now - devices_[index].lastSeen) >= timeoutMs_) {
            removeAt(index);
        } else {
            if (now >= devices_[index].lastSeen &&
                now - devices_[index].lastSeen >=
                    SentinelConfig::kActivityStaleMs) {
                devices_[index].packetsPerMinute = 0;
            }
            ++index;
        }
    }
}

bool DeviceManager::setKnown(const uint8_t mac[6], bool known) {
    if (!isTrackableMac(mac)) {
        return false;
    }

    const int deviceIndex = findIndex(mac);
    if (known) {
        if (!rememberKnown(mac)) {
            return false;
        }
    } else {
        const int knownIndex = findKnownIndex(mac);
        if (knownIndex >= 0) {
            size_t i = (size_t)knownIndex;
            while (i + 1 < knownCount_) {
                std::memcpy(knownMacs_[i], knownMacs_[i + 1], 6);
                i++;
            }
            --knownCount_;
        }
    }

    if (deviceIndex >= 0) {
        devices_[deviceIndex].known = known;
    }
    return true;
}

size_t DeviceManager::deviceCount() const {
    return deviceCount_;
}

const Device* DeviceManager::deviceAt(size_t index) const {
    if (index >= deviceCount_) {
        return nullptr;
    }
    return &devices_[index];
}

const Device* DeviceManager::findByMac(const uint8_t mac[6]) const {
    if (!isTrackableMac(mac)) {
        return nullptr;
    }
    int index = findIndex(mac);
    if (index < 0) {
        return nullptr;
    }
    return &devices_[index];
}

bool DeviceManager::configureDistance(float rssiAtOneMeter,
                                      float pathLossExponent) {
    return distanceEstimator_.configure(rssiAtOneMeter, pathLossExponent);
}

unsigned long DeviceManager::timeoutMs() const {
    return timeoutMs_;
}

bool DeviceManager::isTrackableMac(const uint8_t mac[6]) {
    if (mac == nullptr || (mac[0] & 0x01) != 0) {
        return false;
    }

    for (size_t i = 0; i < 6; ++i) {
        if (mac[i] != 0) {
            return true;
        }
    }
    return false;
}

int DeviceManager::findIndex(const uint8_t mac[6]) const {
    for (size_t i = 0; i < deviceCount_; ++i) {
        if (std::memcmp(devices_[i].mac, mac, 6) == 0) {
            return (int)i;
        }
    }
    return -1;
}

int DeviceManager::findKnownIndex(const uint8_t mac[6]) const {
    for (size_t i = 0; i < knownCount_; ++i) {
        if (std::memcmp(knownMacs_[i], mac, 6) == 0) {
            return (int)i;
        }
    }
    return -1;
}

int DeviceManager::findEvictionIndex(unsigned long now) const {
    size_t candidate = 0;
    for (size_t i = 1; i < deviceCount_; ++i) {
        const Device& current = devices_[i];
        const Device& selected = devices_[candidate];
        const unsigned long currentAge =
            now >= current.lastSeen ? now - current.lastSeen : 0;
        const unsigned long selectedAge =
            now >= selected.lastSeen ? now - selected.lastSeen : 0;

        if ((!current.known && selected.known) ||
            (current.known == selected.known &&
             (current.seenCount < selected.seenCount ||
              (current.seenCount == selected.seenCount &&
               currentAge > selectedAge)))) {
            candidate = i;
        }
    }
    return (int)candidate;
}

void DeviceManager::removeAt(size_t index) {
    if (index >= deviceCount_) {
        return;
    }

    for (size_t i = index; i + 1 < deviceCount_; ++i) {
        devices_[i] = devices_[i + 1];
        rssiFilters_[i] = rssiFilters_[i + 1];
    }
    --deviceCount_;
    devices_[deviceCount_] = Device{};
    rssiFilters_[deviceCount_].reset();
}

bool DeviceManager::isKnown(const uint8_t mac[6]) const {
    return findKnownIndex(mac) >= 0;
}

bool DeviceManager::rememberKnown(const uint8_t mac[6]) {
    if (findKnownIndex(mac) >= 0) {
        return true;
    }
    if (knownCount_ == kMaxDevices) {
        return false;
    }

    std::memcpy(knownMacs_[knownCount_++], mac, 6);
    return true;
}
