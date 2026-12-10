#include "alert/alert_controller.h"

#include "config.h"

AlertController::AlertController(unsigned long quietPeriodMs)
    : activationStartedMs_(0),
      clearStartedMs_(0),
      quietPeriodMs_(quietPeriodMs),
      quietUntilMs_(0),
      activationPending_(false),
      clearPending_(false),
      active_(false) {}

bool AlertController::update(bool highRisk, unsigned long now) {
    if (highRisk) {
        clearPending_ = false;
        clearStartedMs_ = 0;
        if (!active_) {
            if (!activationPending_) {
                activationPending_ = true;
                activationStartedMs_ = now;
            } else if (now >= activationStartedMs_ &&
                       now - activationStartedMs_ >=
                           SentinelConfig::kAlertActivationMs &&
                       now >= quietUntilMs_) {
                active_ = true;
                activationPending_ = false;
            }
        }
    } else {
        activationPending_ = false;
        activationStartedMs_ = 0;
        if (active_) {
            if (!clearPending_) {
                clearPending_ = true;
                clearStartedMs_ = now;
            } else if (now >= clearStartedMs_ &&
                       now - clearStartedMs_ >=
                           SentinelConfig::kAlertClearMs) {
                active_ = false;
                clearPending_ = false;
                quietUntilMs_ = now + quietPeriodMs_;
            }
        }
    }
    return active_;
}

void AlertController::setQuietPeriod(unsigned long quietPeriodMs) {
    quietPeriodMs_ = quietPeriodMs;
}

bool AlertController::active() const {
    return active_;
}

unsigned long AlertController::quietPeriodMs() const {
    return quietPeriodMs_;
}
