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
constexpr uint32_t kSerialBaudRate = 115200;
constexpr uint32_t kButtonDebounceMs = 35;
constexpr uint32_t kOledRefreshIntervalMs = 500;
constexpr uint32_t kInitialDiscoveryPeriodMs = 15000;
constexpr uint32_t kSerialReportIntervalMs = 5000;
constexpr uint32_t kSerialStatusReportIntervalMs = 10000;
constexpr size_t kMaxSerialCommandLength = 63;

constexpr uint8_t kFirstWifiChannel = 1;
constexpr uint8_t kLastWifiChannel = 13;
constexpr uint32_t kChannelDwellTimeMs = 500;
constexpr uint32_t kWifiScanIntervalMs = 5000;

constexpr size_t kMaxDevices = 64;
constexpr size_t kMaxKnownMacs = 32;
constexpr size_t kMaxScanObservations = 32;
constexpr size_t kSnifferQueueCapacity = 256;
constexpr uint32_t kDeviceTimeoutMs = 300000;
constexpr uint32_t kDeviceExpireIntervalMs = 2000;
constexpr uint32_t kDeviceFreshnessTimeoutMs = 20000;
constexpr size_t kRssiWindowSize = 8;
constexpr size_t kRssiTrendMinimumSamples = 4;
constexpr int kMinimumRssiDbm = -127;
constexpr int kMaximumRssiDbm = 0;
constexpr float kApproachingTrendThresholdDb = 3.0f;
constexpr float kStrongRssiThresholdDbm = -55.0f;
constexpr float kRssiAtOneMeterDbm = -50.0f;
constexpr float kPathLossExponent = 2.0f;
constexpr float kIndoorRssiAtOneMeterDbm = -45.375f;
constexpr float kIndoorPathLossExponent = 1.6876f;
constexpr float kMinimumCalibrationRssiDbm = -120.0f;
constexpr float kMaximumCalibrationRssiDbm = 0.0f;
constexpr float kMinimumPathLossExponent = 0.5f;
constexpr float kMaximumPathLossExponent = 10.0f;

constexpr uint32_t kActivityWindowMs = 60000;
constexpr uint32_t kActivityWarmupMs = 5000;
constexpr uint32_t kActivityStaleMs = kDeviceFreshnessTimeoutMs;
constexpr uint16_t kHighActivityPacketsPerMinute = 60;
constexpr unsigned int kRiskUnknownWeight = 30;
constexpr unsigned int kRiskStrongRssiWeight = 25;
constexpr unsigned int kRiskPersistentWeight = 20;
constexpr unsigned int kRiskApproachingWeight = 15;
constexpr unsigned int kRiskHighActivityWeight = 10;
constexpr uint32_t kRiskPersistenceMinimumSpanMs = 15000;
constexpr uint32_t kRiskPersistenceTimeMs = 60000;
constexpr uint32_t kRiskPersistenceSeenCount = 30;
constexpr unsigned int kRiskMaxScore = 100;
constexpr unsigned int kRiskLowMaxScore = 30;
constexpr unsigned int kRiskMediumMaxScore = 60;
constexpr uint32_t kAlertActivationMs = 3000;
constexpr uint32_t kAlertClearMs = 5000;
constexpr uint32_t kAlertQuietPeriodMs = 60000;
constexpr uint32_t kAlertLedBlinkMs = 500;

}
