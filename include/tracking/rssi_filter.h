#pragma once

#include <cstddef>

#include "config.h"

class RssiFilter {
public:
    static const size_t kWindowSize = SentinelConfig::kRssiWindowSize;

    RssiFilter();

    float addSample(float sample);
    float value() const;
    float trendChange() const;
    size_t sampleCount() const;
    void reset();

private:
    float samples_[kWindowSize];
    float sum_;
    size_t nextIndex_;
    size_t sampleCount_;
};
