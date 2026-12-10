#include "wifi/wifi_scanner.h"

#include <cstring>

WiFiScanner::WiFiScanner(unsigned long timeDiff)
    : scanIntervalMs_(timeDiff),
      lastScanMs_(0),
      hasScanned_(false),
      scanInProgress_(false),
      observationCount_(0) {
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
    delay(100);
    hasScanned_ = false;
    scanInProgress_ = false;
    observationCount_ = 0;
    return true;
}

void WiFiScanner::printObservation(const RadioObservation& observation) {
    char mac[18];
    formatMac(observation.mac, mac, sizeof(mac));
    Serial.printf("BSSID: %s | ", mac);

    if (observation.hasSSID && observation.ssid[0] != '\0') {
        Serial.printf("SSID: %s | ", observation.ssid);
    } else {
        Serial.print("SSID: hidden or unavailable | ");
    }

    Serial.printf("RSSI: %d dBm | ", observation.rssi);
    Serial.printf("CH: %d | ", observation.channel);
    Serial.printf("TS: %lu ms\n", observation.timestamp);
}

bool WiFiScanner::collectResults(int foundNetworks) {
    observationCount_ = 0;
    if (foundNetworks < 0) {
        Serial.printf("WiFi scan failed (%d)\n", foundNetworks);
        WiFi.scanDelete();
        return false;
    }

    const unsigned long timestamp = millis();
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
        Serial.println("No WiFi networks found");
    }
    return true;
}

bool WiFiScanner::update() {
    const unsigned long now = millis();
    if (scanInProgress_) {
        const int foundNetworks = WiFi.scanComplete();
        if (foundNetworks == WIFI_SCAN_RUNNING) {
            return false;
        }
        scanInProgress_ = false;
        return collectResults(foundNetworks);
    }

    if (!hasScanned_ || (now - lastScanMs_) >= scanIntervalMs_) {
        lastScanMs_ = now;
        hasScanned_ = true;
        observationCount_ = 0;
        const int status = WiFi.scanNetworks(true);
        if (status != WIFI_SCAN_RUNNING) {
            Serial.printf("Unable to start WiFi scan (%d)\n", status);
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
