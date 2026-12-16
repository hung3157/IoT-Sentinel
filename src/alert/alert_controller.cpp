#include "alert/alert_controller.h"

#include "core/time_utils.h"

AlertController::AlertController(uint32_t quietPeriodMs)
    : activationStartedMs_(0),
      clearStartedMs_(0),
      quietStartedMs_(0),
      quietPeriodMs_(quietPeriodMs),
      activationPending_(false),
      clearPending_(false),
      quietPeriodPending_(false),
      active_(false) {}

bool AlertController::update(bool highRisk, uint32_t now) {
    if (highRisk) {
        clearPending_ = false;
        if (!active_) {
            if (!activationPending_) {
                activationPending_ = true;
                activationStartedMs_ = now;
            } else {
                const bool activationElapsed = SentinelTime::hasElapsed(
                    now, activationStartedMs_,
                    SentinelConfig::kAlertActivationMs);
                const bool quietElapsed =
                    !quietPeriodPending_ ||
                    SentinelTime::hasElapsed(now, quietStartedMs_,
                                             quietPeriodMs_);
                if (activationElapsed && quietElapsed) {
                    active_ = true;
                    activationPending_ = false;
                    quietPeriodPending_ = false;
                }
            }
        }
    } else {
        activationPending_ = false;
        if (active_) {
            if (!clearPending_) {
                clearPending_ = true;
                clearStartedMs_ = now;
            } else if (SentinelTime::hasElapsed(
                           now, clearStartedMs_,
                           SentinelConfig::kAlertClearMs)) {
                active_ = false;
                clearPending_ = false;
                quietStartedMs_ = now;
                quietPeriodPending_ = true;
            }
        }
    }
    return active_;
}

void AlertController::setQuietPeriod(uint32_t quietPeriodMs) {
    quietPeriodMs_ = quietPeriodMs;
}

bool AlertController::active() const {
    return active_;
}

uint32_t AlertController::quietPeriodMs() const {
    return quietPeriodMs_;
}
