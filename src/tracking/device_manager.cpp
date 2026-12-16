#include "tracking/device_manager.h"

#include <climits>
#include <cmath>
#include <cstring>

DeviceManager::DeviceManager(uint32_t timeoutMs)
    : deviceCount_(0), knownCount_(0), timeoutMs_(timeoutMs) {
    for (size_t i = 0; i < kMaxDevices; ++i) {
        devices_[i] = Device{};
        rssiFilters_[i].reset();
    }
    for (size_t i = 0; i < kMaxKnownMacs; ++i) {
        std::memset(knownMacs_[i], 0, sizeof(knownMacs_[i]));
    }
}

bool DeviceManager::update(const RadioObservation& observation) {
    if (!isTrackableMac(observation.mac) ||
        observation.rssi < SentinelConfig::kMinimumRssiDbm ||
        observation.rssi > SentinelConfig::kMaximumRssiDbm ||
        observation.channel < SentinelConfig::kFirstWifiChannel ||
        observation.channel > SentinelConfig::kLastWifiChannel) {
        return false;
    }

    int index = findIndex(observation.mac);
    bool created = false;
    if (index < 0) {
        if (deviceCount_ == kMaxDevices) {
            index = findEvictionIndex(observation.timestamp);
            if (index < 0) {
                return false;
            }
            removeAt((size_t)index);
        }
        index = (int)deviceCount_;
        deviceCount_++;
        created = true;
        devices_[index] = Device{};
        std::memcpy(devices_[index].mac, observation.mac,
                    sizeof(devices_[index].mac));
        devices_[index].firstSeen = observation.timestamp;
        devices_[index].presenceStartedAt = observation.timestamp;
        devices_[index].known = isKnown(observation.mac);
        rssiFilters_[index].reset();
    }

    Device& device = devices_[index];
    uint32_t gap = 0;
    if (!created &&
        !SentinelTime::elapsed(observation.timestamp, device.lastSeen, gap)) {
        return false;
    }
    const uint32_t previousLastSeen = device.lastSeen;

    if (!created && gap >= timeoutMs_) {
        const bool known = device.known;
        device = Device{};
        std::memcpy(device.mac, observation.mac, sizeof(device.mac));
        device.firstSeen = observation.timestamp;
        device.presenceStartedAt = observation.timestamp;
        device.known = known;
        rssiFilters_[index].reset();
    } else if (!created &&
               gap > SentinelConfig::kDeviceFreshnessTimeoutMs) {
        device.presenceStartedAt = observation.timestamp;
        device.presenceObservationCount = 0;
        device.activityWindowCount = 0;
        device.activityWindowStarted = observation.timestamp;
        device.packetsPerMinute = 0;
        device.rssiTrend = RSSI_STABLE;
        device.hasDistanceEstimate = false;
        device.stale = true;
        rssiFilters_[index].reset();
    }

    device.rawRSSI = observation.rssi;
    device.filteredRSSI =
        rssiFilters_[index].addSample(static_cast<float>(observation.rssi));
    if (!std::isfinite(device.filteredRSSI)) {
        return false;
    }
    device.channel = observation.channel;
    device.lastFrameType = observation.frameType;
    device.frameSubtype = observation.frameSubtype;
    device.lastSeen = observation.timestamp;
    device.stale = false;
    if (device.seenCount < UINT32_MAX) {
        ++device.seenCount;
    }
    if (device.presenceObservationCount < UINT32_MAX) {
        ++device.presenceObservationCount;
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

        uint32_t windowElapsed = 0;
        const bool windowTimeValid =
            SentinelTime::elapsed(observation.timestamp,
                                  device.activityWindowStarted,
                                  windowElapsed);
        if (device.activityWindowCount == 0 || !windowTimeValid ||
            windowElapsed >= SentinelConfig::kActivityWindowMs) {
            uint32_t gapFromPreviousObservation = 0;
            const bool activityContinued =
                !created &&
                SentinelTime::elapsed(observation.timestamp,
                                      previousLastSeen,
                                      gapFromPreviousObservation) &&
                gapFromPreviousObservation <=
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
        uint32_t elapsed = 0;
        if (SentinelTime::elapsed(observation.timestamp,
                                  device.activityWindowStarted, elapsed) &&
            elapsed >= SentinelConfig::kActivityWarmupMs) {
            uint32_t rate =
                (static_cast<uint32_t>(device.activityWindowCount) *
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

void DeviceManager::expire(uint32_t now) {
    size_t index = 0;
    while (index < deviceCount_) {
        uint32_t age = 0;
        if (!SentinelTime::elapsed(now, devices_[index].lastSeen, age)) {
            ++index;
        } else if (age >= timeoutMs_) {
            removeAt(index);
        } else {
            Device& device = devices_[index];
            if (age > SentinelConfig::kDeviceFreshnessTimeoutMs &&
                !device.stale) {
                device.stale = true;
                device.packetsPerMinute = 0;
                device.activityWindowCount = 0;
                device.rssiTrend = RSSI_STABLE;
                device.hasDistanceEstimate = false;
                rssiFilters_[index].reset();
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
    if (!distanceEstimator_.configure(rssiAtOneMeter, pathLossExponent)) {
        return false;
    }
    for (size_t i = 0; i < deviceCount_; ++i) {
        if (rssiFilters_[i].sampleCount() == 0) {
            devices_[i].hasDistanceEstimate = false;
            continue;
        }
        devices_[i].hasDistanceEstimate = distanceEstimator_.estimateMeters(
            devices_[i].filteredRSSI, devices_[i].distanceMeters);
    }
    return true;
}

uint32_t DeviceManager::timeoutMs() const {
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

int DeviceManager::findEvictionIndex(uint32_t now) const {
    size_t candidate = 0;
    for (size_t i = 1; i < deviceCount_; ++i) {
        const Device& current = devices_[i];
        const Device& selected = devices_[candidate];
        uint32_t currentAge = 0;
        uint32_t selectedAge = 0;
        if (!SentinelTime::elapsed(now, current.lastSeen, currentAge)) {
            currentAge = 0;
        }
        if (!SentinelTime::elapsed(now, selected.lastSeen, selectedAge)) {
            selectedAge = 0;
        }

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
    if (knownCount_ == kMaxKnownMacs) {
        return false;
    }

    std::memcpy(knownMacs_[knownCount_++], mac, 6);
    return true;
}
