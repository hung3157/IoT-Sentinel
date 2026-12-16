#include "tracking/distance_estimator.h"

#include <cmath>
#include <limits>

DistanceEstimator::DistanceEstimator()
    : rssiAtOneMeter_(SentinelConfig::kRssiAtOneMeterDbm),
      pathLossExponent_(SentinelConfig::kPathLossExponent),
      configured_(true) {}

bool DistanceEstimator::configure(float rssiAtOneMeter,
                                  float pathLossExponent) {
    if (!std::isfinite(rssiAtOneMeter) ||
        rssiAtOneMeter < SentinelConfig::kMinimumCalibrationRssiDbm ||
        rssiAtOneMeter >= SentinelConfig::kMaximumCalibrationRssiDbm ||
        !std::isfinite(pathLossExponent) ||
        pathLossExponent < SentinelConfig::kMinimumPathLossExponent ||
        pathLossExponent > SentinelConfig::kMaximumPathLossExponent) {
        return false;
    }

    rssiAtOneMeter_ = rssiAtOneMeter;
    pathLossExponent_ = pathLossExponent;
    configured_ = true;
    return true;
}

bool DistanceEstimator::estimateMeters(float filteredRssi,
                                       float& distanceMeters) const {
    if (!configured_ || !std::isfinite(filteredRssi) ||
        filteredRssi < SentinelConfig::kMinimumRssiDbm ||
        filteredRssi > SentinelConfig::kMaximumRssiDbm) {
        return false;
    }

    const double exponent =
        (static_cast<double>(rssiAtOneMeter_) - filteredRssi) /
        (10.0 * pathLossExponent_);
    const double estimate = std::pow(10.0, exponent);
    if (!std::isfinite(estimate) || estimate <= 0.0 ||
        estimate > std::numeric_limits<float>::max()) {
        return false;
    }

    distanceMeters = static_cast<float>(estimate);
    return true;
}
