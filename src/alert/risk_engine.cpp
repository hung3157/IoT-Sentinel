#include "alert/risk_engine.h"

RiskAssessment RiskEngine::evaluate(const Device& device,
                                    unsigned long now) const {
    unsigned int score = 0;
    uint32_t reasons = RISK_REASON_NONE;
    if (!device.known) {
        score += SentinelConfig::kRiskUnknownWeight;
        reasons |= RISK_REASON_UNKNOWN;
    }
    if (device.filteredRSSI >= SentinelConfig::kStrongRssiThresholdDbm) {
        score += SentinelConfig::kRiskStrongRssiWeight;
        reasons |= RISK_REASON_STRONG_RSSI;
    }
    if (device.seenCount >= SentinelConfig::kRiskPersistenceSeenCount ||
        (now >= device.firstSeen &&
         now - device.firstSeen >= SentinelConfig::kRiskPersistenceMs)) {
        score += SentinelConfig::kRiskPersistentWeight;
        reasons |= RISK_REASON_PERSISTENT;
    }
    if (device.rssiTrend == RSSI_APPROACHING) {
        score += SentinelConfig::kRiskApproachingWeight;
        reasons |= RISK_REASON_APPROACHING;
    }
    if (device.packetsPerMinute >=
        SentinelConfig::kHighActivityPacketsPerMinute) {
        score += SentinelConfig::kRiskHighActivityWeight;
        reasons |= RISK_REASON_HIGH_ACTIVITY;
    }

    if (score > SentinelConfig::kRiskMaxScore) {
        score = SentinelConfig::kRiskMaxScore;
    }

    RiskAssessment assessment{};
    assessment.score = (uint8_t)score;
    assessment.reasons = reasons;
    if (score <= SentinelConfig::kRiskMediumMaxScore) {
        assessment.level = RISK_LOW;
    } else if (score <= SentinelConfig::kRiskHighMaxScore) {
        assessment.level = RISK_MEDIUM;
    } else {
        assessment.level = RISK_HIGH;
    }
    return assessment;
}
