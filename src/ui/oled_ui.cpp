#include "ui/oled_ui.h"

#include <cstring>

#include <Wire.h>

namespace {

const char* roleGuessLabel(const Device& device) {
    if (device.beaconCount > 0 || device.probeResponseCount > 0) {
        return "AP?";
    }
    if (device.probeRequestCount > 0) {
        return "CLIENT?";
    }
    return "UNKNOWN";
}
}

OledUi::OledUi(uint8_t sdaPin, uint8_t sclPin, uint8_t address)
    : display_(SentinelConfig::kOledWidth, SentinelConfig::kOledHeight,
               &Wire, -1),
      sdaPin_(sdaPin),
      sclPin_(sclPin),
      address_(address),
      lastRenderMs_(0),
      initialized_(false),
      noticeUntilMs_(0) {
    notice_[0] = '\0';
}

bool OledUi::begin() {
    Wire.begin(sdaPin_, sclPin_);
    Wire.setClock(400000);
    initialized_ = display_.begin(SSD1306_SWITCHCAPVCC, address_);
    if (!initialized_) {
        return false;
    }
    display_.clearDisplay();
    display_.setTextColor(SSD1306_WHITE);
    display_.setTextSize(1);
    display_.display();
    return true;
}

void OledUi::showNotice(const char* notice, unsigned long now,
                        unsigned long durationMs) {
    std::strncpy(notice_, notice, sizeof(notice_) - 1);
    notice_[sizeof(notice_) - 1] = '\0';
    noticeUntilMs_ = now + durationMs;
}

void OledUi::update(const DeviceManager& devices, size_t selectedIndex,
                    bool detailMode, unsigned long now,
                    DeviceFilter filter,
                    size_t matchedCount,
                    size_t detailIndex,
                    bool forceRender,
                    bool showInitialScan) {
    if (!initialized_ ||
        (!forceRender &&
         (now - lastRenderMs_) < SentinelConfig::kOledRefreshIntervalMs)) {
        return;
    }
    lastRenderMs_ = now;
    display_.clearDisplay();

    if (showInitialScan) {
        renderInitialScan(devices.deviceCount());
    } else if (detailMode && devices.deviceCount() > 0) {
        size_t index = detailIndex;
        if (index >= devices.deviceCount()) {
            index = 0;
        }
        renderDetail(*devices.deviceAt(index), now);
    } else {
        renderList(devices, selectedIndex, filter, matchedCount);
    }

    if (notice_[0] != '\0') {
        if (now >= noticeUntilMs_) {
            notice_[0] = '\0';
        } else {
            display_.fillRect(0, 52, 128, 12, SSD1306_BLACK);
            display_.setCursor(0, 52);
            display_.print(notice_);
        }
    }
    display_.display();
}

void OledUi::renderInitialScan(size_t deviceCount) {
    display_.setCursor(0, 0);
    display_.println("INITIAL WIFI SCAN");
    display_.drawFastHLine(0, 10, 128, SSD1306_WHITE);
    display_.setCursor(0, 24);
    display_.println("Collecting devices...");
    display_.setCursor(0, 40);
    display_.printf("Found: %u", (unsigned)deviceCount);
    display_.setCursor(0, 54);
    display_.print("Please wait");
}

void OledUi::renderList(const DeviceManager& devices, size_t selectedIndex,
                        DeviceFilter filter, size_t matchedCount) {
    display_.setCursor(0, 0);
    if (filter == DEVICE_FILTER_UNKNOWN) {
        display_.printf("UNKNOWN (%u)", (unsigned)matchedCount);
    } else if (filter == DEVICE_FILTER_KNOWN) {
        display_.printf("KNOWN (%u)", (unsigned)matchedCount);
    } else {
        display_.printf("ALL (%u)", (unsigned)matchedCount);
    }
    display_.drawFastHLine(0, 10, 128, SSD1306_WHITE);

    if (matchedCount == 0) {
        display_.setCursor(0, 26);
        if (devices.deviceCount() == 0) {
            display_.println("Scanning...");
        } else if (filter == DEVICE_FILTER_UNKNOWN) {
            display_.println("No unknown devices");
        } else if (filter == DEVICE_FILTER_KNOWN) {
            display_.println("No known devices");
        } else {
            display_.println("No devices");
        }
        return;
    }

    size_t start = 0;
    if (selectedIndex >= 3) {
        start = selectedIndex - 2;
    }
    size_t filteredIndex = 0;
    size_t renderedRows = 0;
    for (size_t i = 0; i < devices.deviceCount() && renderedRows < 3; ++i) {
        const Device* device = devices.deviceAt(i);
        const bool matchesFilter =
            filter == DEVICE_FILTER_ALL ||
            (filter == DEVICE_FILTER_UNKNOWN && !device->known) ||
            (filter == DEVICE_FILTER_KNOWN && device->known);
        if (!matchesFilter) {
            continue;
        }
        if (filteredIndex < start) {
            ++filteredIndex;
            continue;
        }

        const int16_t y = 14 + renderedRows * 16;
        display_.setCursor(0, y);
        if (filteredIndex == selectedIndex) {
            display_.print(">");
        } else {
            display_.print(" ");
        }
        if (device->known) {
            display_.print("KNOWN ");
        } else {
            display_.print("UNKNOWN ");
        }
        if (device->hasSSID) {
            char ssid[9];
            std::strncpy(ssid, device->ssid, sizeof(ssid) - 1);
            ssid[sizeof(ssid) - 1] = '\0';
            display_.print(ssid);
        } else {
            char mac[18];
            formatMac(device->mac, mac, sizeof(mac));
            display_.print(mac + 9);
        }
        display_.setCursor(7, y + 8);
        display_.printf("RSSI %d dBm", device->rawRSSI);
        ++filteredIndex;
        ++renderedRows;
    }
}

void OledUi::renderDetail(const Device& device, unsigned long now) {
    const RiskAssessment risk = RiskEngine().evaluate(device, now);
    display_.setCursor(0, 0);
    display_.printf("%s ROLE %s",
                    device.known ? "KNOWN" : "UNKNOWN",
                    roleGuessLabel(device));

    display_.setCursor(0, 8);
    if (device.hasSSID) {
        char ssid[16];
        size_t length = 0;
        while (length < sizeof(ssid) - 1 &&
               device.ssid[length] != '\0') {
            const char value = device.ssid[length];
            ssid[length] =
                value >= 32 && value <= 126 ? value : '_';
            ++length;
        }
        ssid[length] = '\0';
        display_.printf("SSID: %s", ssid);
    } else {
        display_.print("SSID: --");
    }

    display_.setCursor(0, 16);
    char mac[18];
    formatMac(device.mac, mac, sizeof(mac));
    display_.printf("MAC %s", mac);

    display_.setCursor(0, 24);
    display_.printf("R:%.0f dBm | ", device.filteredRSSI);
    if (device.hasDistanceEstimate) {
        display_.printf("D:%.0fm", device.distanceMeters);
    } else {
        display_.print("D:--");
    }

    display_.setCursor(0, 32);
    display_.printf("CH %d", device.channel);

    display_.setCursor(0, 40);
    const unsigned long ageSeconds =
        now >= device.lastSeen ? (now - device.lastSeen) / 1000UL : 0;
    display_.printf("AGE %lus | SEEN ", ageSeconds);
    if (device.seenCount < 1000) {
        display_.printf("%lu", device.seenCount);
    } else if (device.seenCount < 1000000) {
        display_.printf("%luk", device.seenCount / 1000);
    } else {
        display_.printf("%luM", device.seenCount / 1000000);
    }

    display_.setCursor(0, 48);
    display_.printf("TREND: %s", trendLabel(device.rssiTrend));

    display_.setCursor(0, 56);
    display_.printf("RISK: %s %u/100", riskLabel(risk.level),
                    (unsigned)risk.score);
}

const char* OledUi::riskLabel(RiskLevel level) {
    switch (level) {
        case RISK_LOW:
            return "LOW";
        case RISK_MEDIUM:
            return "MEDIUM";
        case RISK_HIGH:
            return "HIGH";
    }
    return "UNKNOWN";
}

const char* OledUi::trendLabel(RssiTrend trend) {
    switch (trend) {
        case RSSI_APPROACHING:
            return "APPROACHING";
        case RSSI_STABLE:
            return "STABLE";
        case RSSI_MOVING_AWAY:
            return "MOVING AWAY";
    }
    return "UNKNOWN";
}
