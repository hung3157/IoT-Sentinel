#pragma once

#include <cstddef>
#include <cstdint>

namespace SentinelConfig {

constexpr uint8_t kOledSdaPin = 21;
constexpr uint8_t kOledSclPin = 22;
constexpr uint8_t kOledI2cAddress = 0x3C;
constexpr uint8_t kOledWidth = 128;
constexpr uint8_t kOledHeight = 64;
constexpr uint8_t kNextButtonPin = 32;
constexpr uint8_t kModeButtonPin = 33;
constexpr uint8_t kPrevButtonPin = 26;
constexpr uint8_t kMarkButtonPin = 27;
constexpr uint8_t kFilterButtonPin = 18;
constexpr uint8_t kAlertLedPin = 25;
constexpr unsigned long kButtonDebounceMs = 20;
constexpr unsigned long kOledRefreshIntervalMs = 1000;
constexpr unsigned long kInitialDiscoveryPeriodMs = 15000;
constexpr unsigned long kStartupLedBlinkMs = 300;

constexpr uint8_t kFirstWifiChannel = 1;
constexpr uint8_t kLastWifiChannel = 13;
constexpr unsigned long kChannelDwellTimeMs = 500;
constexpr unsigned long kWifiScanIntervalMs = 5000;

constexpr size_t kMaxDevices = 64;
constexpr size_t kMaxScanObservations = 32;
constexpr unsigned long kDeviceTimeoutMs = 300000;
constexpr unsigned long kDeviceExpireIntervalMs = 2000;
constexpr size_t kRssiWindowSize = 8;
constexpr float kApproachingTrendThresholdDb = 3.0f;
constexpr float kStrongRssiThresholdDbm = -55.0f;
constexpr float kRssiAtOneMeterDbm = -50.0f;
constexpr float kPathLossExponent = 2.0f;

constexpr unsigned long kActivityWindowMs = 60000;
constexpr unsigned long kActivityWarmupMs = 5000;
constexpr unsigned long kActivityStaleMs = 5000;
constexpr uint16_t kHighActivityPacketsPerMinute = 60;
constexpr unsigned int kRiskUnknownWeight = 30;
constexpr unsigned int kRiskStrongRssiWeight = 25;
constexpr unsigned int kRiskPersistentWeight = 20;
constexpr unsigned int kRiskApproachingWeight = 15;
constexpr unsigned int kRiskHighActivityWeight = 10;
constexpr unsigned long kRiskPersistenceMs = 60000;
constexpr unsigned long kRiskPersistenceSeenCount = 30;
constexpr unsigned int kRiskMaxScore = 100;
constexpr unsigned int kRiskMediumMaxScore = 30;
constexpr unsigned int kRiskHighMaxScore = 60;
constexpr unsigned long kAlertActivationMs = 3000;
constexpr unsigned long kAlertClearMs = 5000;
constexpr unsigned long kAlertQuietPeriodMs = 60000;
constexpr unsigned long kAlertLedBlinkMs = 500;

}
