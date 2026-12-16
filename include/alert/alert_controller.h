#pragma once

#include <cstdint>

#include "config.h"

class AlertController {
public:
    explicit AlertController(
        uint32_t quietPeriodMs = SentinelConfig::kAlertQuietPeriodMs);

    bool update(bool highRisk, uint32_t now);
    void setQuietPeriod(uint32_t quietPeriodMs);
    bool active() const;
    uint32_t quietPeriodMs() const;

private:
    uint32_t activationStartedMs_;
    uint32_t clearStartedMs_;
    uint32_t quietStartedMs_;
    uint32_t quietPeriodMs_;
    bool activationPending_;
    bool clearPending_;
    bool quietPeriodPending_;
    bool active_;
};
