#pragma once

class AlertController {
public:
    explicit AlertController(unsigned long quietPeriodMs = 60000);

    bool update(bool highRisk, unsigned long now);
    void setQuietPeriod(unsigned long quietPeriodMs);
    bool active() const;
    unsigned long quietPeriodMs() const;

private:
    unsigned long activationStartedMs_;
    unsigned long clearStartedMs_;
    unsigned long quietPeriodMs_;
    unsigned long quietUntilMs_;
    bool activationPending_;
    bool clearPending_;
    bool active_;
};
