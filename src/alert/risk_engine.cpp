#include "alert/risk_engine.h"

RiskAssessment RiskEngine::evaluate(const Device& device,
                                    uint32_t now) const {
    unsigned int score = 0;
    uint32_t reasons = RISK_REASON_NONE;
    const bool fresh = !isDeviceStale(device, now);
    if (!device.known) {
        score += SentinelConfig::kRiskUnknownWeight;
        reasons |= RISK_REASON_UNKNOWN;
    }
    if (fresh &&
        device.filteredRSSI >= SentinelConfig::kStrongRssiThresholdDbm) {
        score += SentinelConfig::kRiskStrongRssiWeight;
        reasons |= RISK_REASON_STRONG_RSSI;
    }
    if (fresh) {
        uint32_t presenceSpan = 0;
        const bool spanValid =
            SentinelTime::elapsed(device.lastSeen, device.presenceStartedAt,
                                  presenceSpan);
        const bool repeatedLongPresence =
            spanValid && device.presenceObservationCount >= 2 &&
            presenceSpan >= SentinelConfig::kRiskPersistenceTimeMs;
        const bool observedPersistence =
            spanValid &&
            device.presenceObservationCount >=
                SentinelConfig::kRiskPersistenceSeenCount &&
            presenceSpan >= SentinelConfig::kRiskPersistenceMinimumSpanMs;
        if (repeatedLongPresence || observedPersistence) {
            score += SentinelConfig::kRiskPersistentWeight;
            reasons |= RISK_REASON_PERSISTENT;
        }
    }
    if (fresh && device.rssiTrend == RSSI_APPROACHING) {
        score += SentinelConfig::kRiskApproachingWeight;
        reasons |= RISK_REASON_APPROACHING;
    }
    if (fresh && device.packetsPerMinute >=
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
    if (score <= SentinelConfig::kRiskLowMaxScore) {
        assessment.level = RISK_LOW;
    } else if (score <= SentinelConfig::kRiskMediumMaxScore) {
        assessment.level = RISK_MEDIUM;
    } else {
        assessment.level = RISK_HIGH;
    }
    return assessment;
}
