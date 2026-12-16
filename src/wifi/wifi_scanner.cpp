#include "wifi/wifi_scanner.h"

#include <cstring>

#include "core/time_utils.h"

WiFiScanner::WiFiScanner(uint32_t timeDiff)
    : scanIntervalMs_(timeDiff),
      lastScanMs_(0),
      hasScanned_(false),
      scanInProgress_(false),
      observationCount_(0),
      pendingEvent_(WIFI_SCAN_EVENT_NONE),
      pendingErrorCode_(0) {
    for (size_t i = 0; i < kMaxObservations; ++i) {
        observations_[i] = RadioObservation{};
    }
}

bool WiFiScanner::begin() {
    if (!WiFi.mode(WIFI_STA)) {
        Serial.println("Unable to start WiFi station mode");
        return false;
    }
    if (!WiFi.setSleep(false)) {
        Serial.println("Unable to disable WiFi sleep");
        return false;
    }
    WiFi.disconnect();
    hasScanned_ = false;
    scanInProgress_ = false;
    observationCount_ = 0;
    return true;
}

bool WiFiScanner::collectResults(int foundNetworks) {
    observationCount_ = 0;
    if (foundNetworks < 0) {
        pendingEvent_ = WIFI_SCAN_EVENT_FAILED;
        pendingErrorCode_ = foundNetworks;
        WiFi.scanDelete();
        return false;
    }

    const uint32_t timestamp = static_cast<uint32_t>(millis());
    for (int i = 0; i < foundNetworks && i < kMaxObservations; ++i) {
        RadioObservation observation{};

        const uint8_t* bssid = WiFi.BSSID(i);
        if (bssid == nullptr) {
            continue;
        }
        memcpy(observation.mac, bssid, sizeof(observation.mac));

        observation.rssi = WiFi.RSSI(i);
        observation.channel = WiFi.channel(i);
        observation.timestamp = timestamp;

        const String ssid = WiFi.SSID(i);
        const size_t ssidLength = ssid.length() < sizeof(observation.ssid) - 1
                                      ? ssid.length()
                                      : sizeof(observation.ssid) - 1;
        std::memcpy(observation.ssid, ssid.c_str(), ssidLength);
        observation.ssid[ssidLength] = '\0';
        observation.hasSSID = ssidLength > 0;
        observations_[observationCount_++] = observation;
    }

    WiFi.scanDelete();
    if (observationCount_ == 0) {
        pendingEvent_ = WIFI_SCAN_EVENT_EMPTY;
    }
    return true;
}

bool WiFiScanner::update() {
    const uint32_t now = static_cast<uint32_t>(millis());
    if (scanInProgress_) {
        const int foundNetworks = WiFi.scanComplete();
        if (foundNetworks == WIFI_SCAN_RUNNING) {
            return false;
        }
        scanInProgress_ = false;
        return collectResults(foundNetworks);
    }

    if (!hasScanned_ ||
        SentinelTime::hasElapsed(now, lastScanMs_, scanIntervalMs_)) {
        lastScanMs_ = now;
        hasScanned_ = true;
        observationCount_ = 0;
        const int status = WiFi.scanNetworks(true);
        if (status != WIFI_SCAN_RUNNING) {
            pendingEvent_ = WIFI_SCAN_EVENT_FAILED;
            pendingErrorCode_ = status;
            WiFi.scanDelete();
            return false;
        }
        scanInProgress_ = true;
    }
    return false;
}

const RadioObservation* WiFiScanner::observations() const {
    return observations_;
}

size_t WiFiScanner::observationCount() const {
    return observationCount_;
}

bool WiFiScanner::takeEvent(WiFiScanEvent& event, int& errorCode) {
    if (pendingEvent_ == WIFI_SCAN_EVENT_NONE) {
        return false;
    }
    event = pendingEvent_;
    errorCode = pendingErrorCode_;
    pendingEvent_ = WIFI_SCAN_EVENT_NONE;
    pendingErrorCode_ = 0;
    return true;
}
