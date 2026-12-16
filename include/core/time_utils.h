#pragma once

#include <cstdint>

namespace SentinelTime {

constexpr uint32_t kMaximumUnambiguousElapsedMs = 0x7FFFFFFFU;

inline bool elapsed(uint32_t now, uint32_t since, uint32_t& result) {
    result = now - since;
    return result <= kMaximumUnambiguousElapsedMs;
}

inline bool hasElapsed(uint32_t now, uint32_t since, uint32_t duration) {
    uint32_t difference = 0;
    return elapsed(now, since, difference) && difference >= duration;
}

}
