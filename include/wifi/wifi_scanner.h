#pragma once

#include <Arduino.h>
#include <cstdint>
#include <WiFi.h>

#include "config.h"
#include "wifi/radio_observation.h"

enum WiFiScanEvent {
    WIFI_SCAN_EVENT_NONE,
    WIFI_SCAN_EVENT_FAILED,
    WIFI_SCAN_EVENT_EMPTY
};

class WiFiScanner {
public:
    static const size_t kMaxObservations =
        SentinelConfig::kMaxScanObservations;

    explicit WiFiScanner(uint32_t scanIntervalMs);

    bool begin();
    bool update();
    bool takeEvent(WiFiScanEvent& event, int& errorCode);

    const RadioObservation* observations() const;
    size_t observationCount() const;

private:
    uint32_t scanIntervalMs_;
    uint32_t lastScanMs_;
    bool hasScanned_;
    bool scanInProgress_;
    size_t observationCount_;
    WiFiScanEvent pendingEvent_;
    int pendingErrorCode_;
    RadioObservation observations_[kMaxObservations];

    bool collectResults(int foundNetworks);
};
