#pragma once

#include <Adafruit_SSD1306.h>

#include "tracking/device_manager.h"
#include "tracking/device_navigator.h"
#include "alert/risk_engine.h"

class OledUi {
public:
    OledUi(uint8_t sdaPin, uint8_t sclPin, uint8_t address = 0x3C);

    bool begin();
    void update(const DeviceManager& devices, size_t selectedIndex,
                bool detailMode, unsigned long now,
                DeviceFilter filter = DEVICE_FILTER_ALL,
                size_t matchedCount = 0,
                size_t detailIndex = 0,
                bool forceRender = false,
                bool showInitialScan = false);
    void showNotice(const char* notice, unsigned long now,
                    unsigned long durationMs = 1800);

private:
    void renderInitialScan(size_t deviceCount);
    void renderList(const DeviceManager& devices, size_t selectedIndex,
                    DeviceFilter filter, size_t matchedCount);
    void renderDetail(const Device& device, unsigned long now);
    static const char* riskLabel(RiskLevel level);
    static const char* trendLabel(RssiTrend trend);

    Adafruit_SSD1306 display_;
    uint8_t sdaPin_;
    uint8_t sclPin_;
    uint8_t address_;
    unsigned long lastRenderMs_;
    bool initialized_;
    char notice_[18];
    unsigned long noticeUntilMs_;
};
