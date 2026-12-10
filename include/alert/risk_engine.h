#pragma once

#include "tracking/device_manager.h"

enum RiskLevel {
    RISK_LOW,
    RISK_MEDIUM,
    RISK_HIGH
};

enum RiskReasonMask : uint32_t {
    RISK_REASON_NONE = 0,
    RISK_REASON_UNKNOWN = 1U << 0,
    RISK_REASON_STRONG_RSSI = 1U << 1,
    RISK_REASON_PERSISTENT = 1U << 2,
    RISK_REASON_APPROACHING = 1U << 3,
    RISK_REASON_HIGH_ACTIVITY = 1U << 4
};

struct RiskAssessment {
    uint8_t score;
    RiskLevel level;
    uint32_t reasons;
};

class RiskEngine {
public:
    RiskAssessment evaluate(const Device& device,
                            unsigned long now) const;
};
