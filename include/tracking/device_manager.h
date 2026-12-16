#pragma once

#include <cstddef>
#include <cstdint>

#include "config.h"
#include "core/time_utils.h"
#include "tracking/distance_estimator.h"
#include "wifi/radio_observation.h"
#include "tracking/rssi_filter.h"

enum RssiTrend {
    RSSI_APPROACHING,
    RSSI_STABLE,
    RSSI_MOVING_AWAY
};

struct Device {
    uint8_t mac[6] = {0, 0, 0, 0, 0, 0};
    char ssid[33] = {};
    bool hasSSID = false;
    int rawRSSI = 0;
    float filteredRSSI = 0.0f;
    float distanceMeters = 0.0f;
    bool hasDistanceEstimate = false;
    int channel = 0;
    RadioFrameType lastFrameType = FRAME_UNKNOWN;
    uint8_t frameSubtype = 0;
    uint32_t firstSeen = 0;
    uint32_t lastSeen = 0;
    uint32_t presenceStartedAt = 0;
    uint32_t seenCount = 0;
    uint32_t presenceObservationCount = 0;
    uint32_t packetCount = 0;
    uint32_t managementFrameCount = 0;
    uint32_t controlFrameCount = 0;
    uint32_t dataFrameCount = 0;
    uint32_t beaconCount = 0;
    uint32_t probeRequestCount = 0;
    uint32_t probeResponseCount = 0;
    uint16_t activityWindowCount = 0;
    uint16_t packetsPerMinute = 0;
    uint32_t activityWindowStarted = 0;
    RssiTrend rssiTrend = RSSI_STABLE;
    bool known = false;
    bool stale = false;
};

inline bool isDeviceStale(const Device& device, uint32_t now) {
    uint32_t age = 0;
    return device.stale ||
           !SentinelTime::elapsed(now, device.lastSeen, age) ||
           age > SentinelConfig::kDeviceFreshnessTimeoutMs;
}

class DeviceManager {
public:
    static const size_t kMaxDevices = SentinelConfig::kMaxDevices;
    static const size_t kMaxKnownMacs = SentinelConfig::kMaxKnownMacs;

    explicit DeviceManager(uint32_t timeoutMs =
                               SentinelConfig::kDeviceTimeoutMs);

    bool update(const RadioObservation& observation);
    void expire(uint32_t now);
    bool setKnown(const uint8_t mac[6], bool known);

    size_t deviceCount() const;
    const Device* deviceAt(size_t index) const;
    const Device* findByMac(const uint8_t mac[6]) const;
    bool configureDistance(float rssiAtOneMeter, float pathLossExponent);
    uint32_t timeoutMs() const;

private:
    static bool isTrackableMac(const uint8_t mac[6]);
    int findIndex(const uint8_t mac[6]) const;
    int findKnownIndex(const uint8_t mac[6]) const;
    int findEvictionIndex(uint32_t now) const;
    void removeAt(size_t index);
    bool isKnown(const uint8_t mac[6]) const;
    bool rememberKnown(const uint8_t mac[6]);

    Device devices_[kMaxDevices];
    RssiFilter rssiFilters_[kMaxDevices];
    uint8_t knownMacs_[kMaxKnownMacs][6];
    size_t deviceCount_;
    size_t knownCount_;
    uint32_t timeoutMs_;
    DistanceEstimator distanceEstimator_;
};
