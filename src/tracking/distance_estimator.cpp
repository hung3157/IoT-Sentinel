#include "tracking/distance_estimator.h"

#include <cmath>

DistanceEstimator::DistanceEstimator()
    : rssiAtOneMeter_(SentinelConfig::kRssiAtOneMeterDbm),
      pathLossExponent_(SentinelConfig::kPathLossExponent),
      configured_(true) {}

bool DistanceEstimator::configure(float rssiAtOneMeter,
                                  float pathLossExponent) {
    if (!std::isfinite(rssiAtOneMeter) || !std::isfinite(pathLossExponent) ||
        pathLossExponent <= 0.0f) {
        return false;
    }

    rssiAtOneMeter_ = rssiAtOneMeter;
    pathLossExponent_ = pathLossExponent;
    configured_ = true;
    return true;
}

bool DistanceEstimator::estimateMeters(float filteredRssi,
                                       float& distanceMeters) const {
    if (!configured_ || !std::isfinite(filteredRssi)) {
        return false;
    }

    const float exponent =
        (rssiAtOneMeter_ - filteredRssi) / (10.0f * pathLossExponent_);
    const float estimate = std::pow(10.0f, exponent);
    if (!std::isfinite(estimate) || estimate <= 0.0f) {
        return false;
    }

    distanceMeters = estimate;
    return true;
}
