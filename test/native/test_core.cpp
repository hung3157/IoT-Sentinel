#include <unity.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

#include "alert/alert_controller.h"
#include "alert/alert_led.h"
#include "core/time_utils.h"
#include "storage/settings_record.h"
#include "tracking/device_manager.h"
#include "tracking/device_navigator.h"
#include "tracking/distance_estimator.h"
#include "alert/risk_engine.h"
#include "tracking/rssi_filter.h"
#include "wifi/wifi_frame_parser.h"

namespace {

RadioObservation makeObservation(uint8_t suffix, int rssi,
                                 unsigned long timestamp,
                                 RadioFrameType frameType = FRAME_UNKNOWN) {
    RadioObservation result{};
    result.mac[0] = 0x02;
    result.mac[5] = suffix;
    result.rssi = rssi;
    result.channel = 6;
    result.timestamp = timestamp;
    result.frameType = frameType;
    return result;
}

void testRssiFilter() {
    RssiFilter filter;
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, filter.value());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -50.0f, filter.addSample(-50.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -52.0f, filter.addSample(-54.0f));

    filter.reset();
    for (int i = 0; i < 8; ++i) {
        filter.addSample(static_cast<float>(-60 + i));
    }
    TEST_ASSERT_EQUAL_UINT32(8, filter.sampleCount());
    TEST_ASSERT_TRUE(filter.trendChange() > 3.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -55.5f, filter.addSample(-52.0f));

    RssiFilter movingAway;
    for (int i = 0; i < 8; ++i) {
        movingAway.addSample(static_cast<float>(-50 - i));
    }
    TEST_ASSERT_TRUE(movingAway.trendChange() < -3.0f);

    const float previousValue = filter.value();
    TEST_ASSERT_TRUE(std::isnan(filter.addSample(NAN)));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, previousValue, filter.value());
    TEST_ASSERT_EQUAL_UINT32(8, filter.sampleCount());
    TEST_ASSERT_TRUE(std::isnan(filter.addSample(-128.0f)));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, previousValue, filter.value());
}

void testDistanceEstimator() {
    DistanceEstimator estimator;
    float distance = 0.0f;
    TEST_ASSERT_TRUE(estimator.configure(-50.0f, 2.0f));
    TEST_ASSERT_TRUE(estimator.estimateMeters(-50.0f, distance));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, distance);
    TEST_ASSERT_TRUE(estimator.estimateMeters(-70.0f, distance));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, distance);
    TEST_ASSERT_FALSE(estimator.configure(-50.0f, 0.0f));
    TEST_ASSERT_FALSE(estimator.configure(-50.0f, NAN));
    TEST_ASSERT_FALSE(estimator.configure(0.0f, 2.0f));
    TEST_ASSERT_FALSE(estimator.configure(-50.0f, 10.1f));
    TEST_ASSERT_TRUE(estimator.estimateMeters(-70.0f, distance));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, distance);
    TEST_ASSERT_FALSE(estimator.estimateMeters(NAN, distance));
}

void testStaleDeviceRiskAndRecovery() {
    DeviceManager devices;
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -50, 1000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -50, 2000, FRAME_DATA)));

    devices.expire(22000);
    const Device* device = devices.deviceAt(0);
    TEST_ASSERT_NOT_NULL(device);
    TEST_ASSERT_FALSE(isDeviceStale(*device, 22000));

    devices.expire(22001);
    device = devices.deviceAt(0);
    TEST_ASSERT_TRUE(device->stale);
    TEST_ASSERT_FALSE(device->hasDistanceEstimate);
    TEST_ASSERT_EQUAL(RSSI_STABLE, device->rssiTrend);
    TEST_ASSERT_EQUAL_UINT16(0, device->packetsPerMinute);
    RiskAssessment staleRisk = RiskEngine().evaluate(*device, 22001);
    TEST_ASSERT_EQUAL_UINT8(SentinelConfig::kRiskUnknownWeight,
                            staleRisk.score);
    TEST_ASSERT_EQUAL_UINT32(RISK_REASON_UNKNOWN, staleRisk.reasons);

    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -50, 23000, FRAME_DATA)));
    device = devices.deviceAt(0);
    TEST_ASSERT_FALSE(device->stale);
    TEST_ASSERT_TRUE(device->hasDistanceEstimate);
    TEST_ASSERT_EQUAL_UINT32(1, device->presenceObservationCount);
    TEST_ASSERT_TRUE(device->rssiTrend == RSSI_STABLE);
}

void testCalibrationRecomputesTrackedDistance() {
    DeviceManager devices;
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -70, 1000, FRAME_DATA)));
    TEST_ASSERT_FLOAT_WITHIN(
        0.02f, 10.0f, devices.deviceAt(0)->distanceMeters);

    TEST_ASSERT_TRUE(devices.configureDistance(-45.0f, 2.0f));
    TEST_ASSERT_FLOAT_WITHIN(
        0.03f, 17.7828f, devices.deviceAt(0)->distanceMeters);
}

void testDeviceTrackingAndExpiry() {
    DeviceManager devices(5000);
    RadioObservation first =
        makeObservation(1, -60, 1000, FRAME_DATA);
    TEST_ASSERT_TRUE(devices.update(first));

    RadioObservation second =
        makeObservation(1, -59, 2000, FRAME_MANAGEMENT);
    second.frameSubtype = 8;
    second.hasSSID = true;
    std::strcpy(second.ssid, "TestNet");
    TEST_ASSERT_TRUE(devices.update(second));
    TEST_ASSERT_EQUAL_UINT32(1, devices.deviceCount());

    const Device* tracked = devices.findByMac(first.mac);
    TEST_ASSERT_NOT_NULL(tracked);
    TEST_ASSERT_EQUAL_UINT32(2, tracked->seenCount);
    TEST_ASSERT_EQUAL_UINT32(2, tracked->packetCount);
    TEST_ASSERT_EQUAL_UINT32(1, tracked->dataFrameCount);
    TEST_ASSERT_EQUAL_UINT32(1, tracked->beaconCount);
    TEST_ASSERT_TRUE(tracked->hasSSID);
    TEST_ASSERT_EQUAL_STRING("TestNet", tracked->ssid);
    TEST_ASSERT_NULL(devices.deviceAt(1));

    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -58, 3000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -57, 4000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -56, 5000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -55, 6000, FRAME_DATA)));
    tracked = devices.findByMac(first.mac);
    TEST_ASSERT_NOT_NULL(tracked);
    TEST_ASSERT_TRUE(tracked->packetsPerMinute >= 60);
    TEST_ASSERT_EQUAL(RSSI_APPROACHING, tracked->rssiTrend);

    RadioObservation probeRequest =
        makeObservation(1, -56, 7000, FRAME_MANAGEMENT);
    probeRequest.frameSubtype = 4;
    TEST_ASSERT_TRUE(devices.update(probeRequest));
    RadioObservation probeResponse =
        makeObservation(1, -56, 8000, FRAME_MANAGEMENT);
    probeResponse.frameSubtype = 5;
    TEST_ASSERT_TRUE(devices.update(probeResponse));
    tracked = devices.findByMac(first.mac);
    TEST_ASSERT_EQUAL_UINT32(1, tracked->probeRequestCount);
    TEST_ASSERT_EQUAL_UINT32(1, tracked->probeResponseCount);

    TEST_ASSERT_TRUE(devices.setKnown(first.mac, true));
    TEST_ASSERT_TRUE(devices.findByMac(first.mac)->known);
    devices.expire(12999);
    TEST_ASSERT_EQUAL_UINT32(1, devices.deviceCount());
    devices.expire(13000);
    TEST_ASSERT_EQUAL_UINT32(0, devices.deviceCount());
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -55, 14000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.findByMac(first.mac)->known);

    RadioObservation multicast = makeObservation(2, -40, 15000);
    multicast.mac[0] = 0x01;
    TEST_ASSERT_FALSE(devices.update(multicast));
    RadioObservation zeroMac{};
    zeroMac.rssi = -40;
    zeroMac.timestamp = 15000;
    TEST_ASSERT_FALSE(devices.update(zeroMac));
}

void testPacketRateSurvivesWindowRollover() {
    DeviceManager devices(120000);
    for (unsigned long timestamp = 1000; timestamp <= 60000;
         timestamp += 1000) {
        TEST_ASSERT_TRUE(devices.update(
            makeObservation(1, -60, timestamp, FRAME_DATA)));
    }

    const Device* device = devices.deviceAt(0);
    TEST_ASSERT_NOT_NULL(device);
    const uint16_t previousRate = device->packetsPerMinute;
    TEST_ASSERT_TRUE(previousRate >= 60);

    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -60, 61000, FRAME_DATA)));
    TEST_ASSERT_EQUAL_UINT16(previousRate,
                             devices.deviceAt(0)->packetsPerMinute);

    for (unsigned long timestamp = 62000; timestamp <= 66000;
         timestamp += 1000) {
        TEST_ASSERT_TRUE(devices.update(
            makeObservation(1, -60, timestamp, FRAME_DATA)));
    }
    TEST_ASSERT_TRUE(devices.deviceAt(0)->packetsPerMinute >= 60);

    devices.expire(86001);
    TEST_ASSERT_EQUAL_UINT16(0, devices.deviceAt(0)->packetsPerMinute);
}

void testEvictionPrefersUnknownLowActivityDevices() {
    DeviceManager devices(100000);
    for (uint16_t suffix = 1;
         suffix <= DeviceManager::kMaxDevices; ++suffix) {
        TEST_ASSERT_TRUE(devices.update(
            makeObservation((uint8_t)suffix, -60,
                            1000 + suffix)));
    }

    const uint8_t knownMac[6] = {0x02, 0, 0, 0, 0, 1};
    TEST_ASSERT_TRUE(devices.setKnown(knownMac, true));
    for (unsigned long timestamp = 5000; timestamp <= 7000;
         timestamp += 1000) {
        TEST_ASSERT_TRUE(devices.update(
            makeObservation(2, -60, timestamp)));
    }

    const uint8_t newDeviceSuffix =
        (uint8_t)(DeviceManager::kMaxDevices + 1);
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(newDeviceSuffix, -50, 8000)));
    TEST_ASSERT_EQUAL_UINT32(DeviceManager::kMaxDevices,
                             devices.deviceCount());
    TEST_ASSERT_NOT_NULL(devices.findByMac(knownMac));
    TEST_ASSERT_NOT_NULL(devices.findByMac(makeObservation(2, 0, 0).mac));
    TEST_ASSERT_NULL(devices.findByMac(makeObservation(3, 0, 0).mac));
    TEST_ASSERT_NOT_NULL(devices.findByMac(
        makeObservation(newDeviceSuffix, 0, 0).mac));
}

void testRiskScoreAndTimestampUnderflow() {
    RiskEngine engine;
    Device device{};
    device.filteredRSSI = -80.0f;
    device.firstSeen = 61000;
    RiskAssessment risk = engine.evaluate(device, 61000);
    TEST_ASSERT_EQUAL_UINT8(30, risk.score);
    TEST_ASSERT_EQUAL(RISK_LOW, risk.level);

    Device boundaryDevice{};
    boundaryDevice.known = true;
    boundaryDevice.filteredRSSI = -50.0f;
    boundaryDevice.lastSeen = 1000;
    boundaryDevice.packetsPerMinute =
        SentinelConfig::kHighActivityPacketsPerMinute;
    risk = engine.evaluate(boundaryDevice, 1000);
    TEST_ASSERT_EQUAL_UINT8(35, risk.score);
    TEST_ASSERT_EQUAL(RISK_MEDIUM, risk.level);
    boundaryDevice.known = false;
    risk = engine.evaluate(boundaryDevice, 1000);
    TEST_ASSERT_EQUAL_UINT8(65, risk.score);
    TEST_ASSERT_EQUAL(RISK_HIGH, risk.level);

    device.firstSeen = std::numeric_limits<uint32_t>::max();
    device.lastSeen = 1000;
    device.presenceStartedAt = std::numeric_limits<uint32_t>::max() - 10;
    device.presenceObservationCount = 30;
    risk = engine.evaluate(device, 1000);
    TEST_ASSERT_EQUAL_UINT8(30, risk.score);
    TEST_ASSERT_EQUAL(RISK_LOW, risk.level);
    TEST_ASSERT_TRUE((risk.reasons & RISK_REASON_UNKNOWN) != 0);
    TEST_ASSERT_TRUE((risk.reasons & RISK_REASON_PERSISTENT) == 0);

    device.seenCount = 30;
    device.lastSeen = 16000;
    device.presenceStartedAt = 1000;
    device.presenceObservationCount = 30;
    device.packetsPerMinute = 60;
    risk = engine.evaluate(device, 16000);
    TEST_ASSERT_EQUAL_UINT8(60, risk.score);
    TEST_ASSERT_EQUAL(RISK_MEDIUM, risk.level);

    device.filteredRSSI = -55.0f;
    device.rssiTrend = RSSI_APPROACHING;
    risk = engine.evaluate(device, 16000);
    TEST_ASSERT_EQUAL_UINT8(100, risk.score);
    TEST_ASSERT_EQUAL(RISK_HIGH, risk.level);
    TEST_ASSERT_TRUE((risk.reasons & RISK_REASON_STRONG_RSSI) != 0);
    TEST_ASSERT_TRUE((risk.reasons & RISK_REASON_APPROACHING) != 0);
    TEST_ASSERT_TRUE((risk.reasons & RISK_REASON_PERSISTENT) != 0);
    TEST_ASSERT_TRUE((risk.reasons & RISK_REASON_HIGH_ACTIVITY) != 0);
}

void testAlertActivationAndQuietPeriod() {
    AlertController alert(10000);
    TEST_ASSERT_FALSE(alert.update(true, 1000));
    TEST_ASSERT_FALSE(alert.update(true, 3999));
    TEST_ASSERT_TRUE(alert.update(true, 4000));

    TEST_ASSERT_TRUE(alert.update(true, 5000));
    TEST_ASSERT_TRUE(alert.update(false, 6000));
    TEST_ASSERT_TRUE(alert.update(false, 10999));
    TEST_ASSERT_FALSE(alert.update(false, 11000));

    TEST_ASSERT_FALSE(alert.update(true, 15000));
    TEST_ASSERT_FALSE(alert.update(true, 17999));
    TEST_ASSERT_TRUE(alert.update(true, 21000));
}

void testAlertTimersSurviveMillisRollover() {
    const uint32_t started =
        std::numeric_limits<uint32_t>::max() - 1000;
    AlertController alert(1000);
    TEST_ASSERT_FALSE(alert.update(true, started));
    TEST_ASSERT_FALSE(alert.update(
        true, started + SentinelConfig::kAlertActivationMs - 1));
    TEST_ASSERT_TRUE(alert.update(
        true, started + SentinelConfig::kAlertActivationMs));

    AlertLed led;
    TEST_ASSERT_FALSE(led.update(false, true, started));
    TEST_ASSERT_TRUE(led.update(true, true, started));
    TEST_ASSERT_TRUE(led.update(
        true, true, started + SentinelConfig::kAlertLedBlinkMs - 1));
    TEST_ASSERT_FALSE(led.update(
        true, true, started + SentinelConfig::kAlertLedBlinkMs));
    TEST_ASSERT_FALSE(led.update(true, false, started + 1000));
}

void testSettingsRecordValidationAndKnownMacSanitizing() {
    PersistedSettingsRecord record{};
    record.calibrationProfile = CALIBRATION_DEFAULT;
    record.ledEnabled = 1;
    record.rssiAtOneMeterDbm = -50.0f;
    record.pathLossExponent = 2.0f;
    record.alertQuietPeriodMs = SentinelConfig::kAlertQuietPeriodMs;
    PersistentSettingsRecord::seal(record);
    TEST_ASSERT_TRUE(PersistentSettingsRecord::isValid(record));

    record.pathLossExponent = 0.1f;
    TEST_ASSERT_FALSE(PersistentSettingsRecord::isValid(record));

    const uint8_t input[][6] = {
        {0x02, 0, 0, 0, 0, 1},
        {0x01, 0, 0, 0, 0, 2},
        {0x02, 0, 0, 0, 0, 1},
        {0, 0, 0, 0, 0, 0},
    };
    uint8_t output[4][6] = {};
    TEST_ASSERT_EQUAL_UINT32(
        1, PersistentSettingsRecord::sanitizeKnownMacs(
               input, 4, output, 4));
    TEST_ASSERT_EQUAL_UINT8(1, output[0][5]);
}

void testKnownMacCapacity() {
    DeviceManager devices;
    uint8_t mac[6] = {0x02, 0, 0, 0, 0, 0};
    for (uint8_t i = 1; i <= DeviceManager::kMaxKnownMacs; ++i) {
        mac[5] = i;
        TEST_ASSERT_TRUE(devices.setKnown(mac, true));
    }
    mac[5] = static_cast<uint8_t>(DeviceManager::kMaxKnownMacs + 1);
    TEST_ASSERT_FALSE(devices.setKnown(mac, true));
    mac[5] = 1;
    TEST_ASSERT_TRUE(devices.setKnown(mac, false));
    mac[5] = static_cast<uint8_t>(DeviceManager::kMaxKnownMacs + 1);
    TEST_ASSERT_TRUE(devices.setKnown(mac, true));
}

void testDeviceNavigationFiltersAndMarking() {
    DeviceManager devices(100000);
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -60, 1000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(2, -60, 2000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(3, -60, 3000, FRAME_DATA)));

    DeviceNavigator navigator;
    TEST_ASSERT_EQUAL(DEVICE_FILTER_ALL, navigator.filter());
    TEST_ASSERT_EQUAL_UINT32(3, navigator.matchedCount(devices));
    TEST_ASSERT_EQUAL_STRING("ALL", navigator.filterName());

    TEST_ASSERT_TRUE(navigator.selected(devices) == nullptr);
    TEST_ASSERT_EQUAL(NAVIGATION_SELECTED_EXPIRED,
                      navigator.sync(devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 1);

    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED, navigator.next(devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 2);
    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED, navigator.previous(devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 1);
    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED, navigator.previous(devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 3);
    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED, navigator.next(devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 1);

    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED,
                      navigator.setFilter(DEVICE_FILTER_UNKNOWN, devices));
    TEST_ASSERT_EQUAL_UINT32(3, navigator.matchedCount(devices));
    TEST_ASSERT_EQUAL_UINT32(3, devices.deviceCount());
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", navigator.filterName());

    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED, navigator.next(devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 2);
    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED,
                      navigator.mark(devices, true, true, false));
    TEST_ASSERT_EQUAL_UINT32(2, navigator.matchedCount(devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 3);

}

void testMarkLastAndOnlyDevices() {
    DeviceManager devices(100000);
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -60, 1000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(2, -60, 2000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.setKnown(makeObservation(2,0,0).mac, true));

    DeviceNavigator navigator;
    navigator.sync(devices);
    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED,
                      navigator.setFilter(DEVICE_FILTER_UNKNOWN, devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 1);
    TEST_ASSERT_EQUAL(NAVIGATION_EMPTY,
                      navigator.mark(devices, true, true, false));
    TEST_ASSERT_EQUAL_UINT32(0, navigator.matchedCount(devices));
    TEST_ASSERT_FALSE(navigator.hasSelection());
    TEST_ASSERT_FALSE(navigator.detailMode());

    DeviceManager lastDevices(100000);
    TEST_ASSERT_TRUE(lastDevices.update(
        makeObservation(1, -60, 1000, FRAME_DATA)));
    TEST_ASSERT_TRUE(lastDevices.update(
        makeObservation(2, -60, 2000, FRAME_DATA)));
    TEST_ASSERT_TRUE(lastDevices.setKnown(
        makeObservation(2,0,0).mac, true));
    DeviceNavigator lastNavigator;
    lastNavigator.sync(lastDevices);
    lastNavigator.setFilter(DEVICE_FILTER_UNKNOWN, lastDevices);
    lastNavigator.next(lastDevices);
    TEST_ASSERT_EQUAL(NAVIGATION_EMPTY,
                      lastNavigator.mark(lastDevices, true, true, false));
    TEST_ASSERT_EQUAL_UINT32(0, lastNavigator.matchedCount(lastDevices));
}

void testKnownFilterMarking() {
    DeviceManager devices(100000);
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -60, 1000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(2, -60, 2000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(3, -60, 3000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.setKnown(makeObservation(1,0,0).mac, true));
    TEST_ASSERT_TRUE(devices.setKnown(makeObservation(2,0,0).mac, true));
    TEST_ASSERT_TRUE(devices.setKnown(makeObservation(3,0,0).mac, true));

    DeviceNavigator navigator;
    navigator.sync(devices);
    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED,
                      navigator.setFilter(DEVICE_FILTER_KNOWN, devices));
    TEST_ASSERT_EQUAL_UINT32(3, navigator.matchedCount(devices));
    navigator.next(devices);
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 2);
    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED,
                      navigator.mark(devices, false, true, false));
    TEST_ASSERT_EQUAL_UINT32(2, navigator.matchedCount(devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 3);
}

void testDeviceNavigationExpiryAndSaveFailure() {
    DeviceManager devices(5000);
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(1, -60, 5000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(2, -60, 6000, FRAME_DATA)));
    TEST_ASSERT_TRUE(devices.update(
        makeObservation(3, -60, 7000, FRAME_DATA)));

    DeviceNavigator navigator;
    navigator.sync(devices);
    navigator.next(devices);
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 2);

    devices.expire(11001);
    TEST_ASSERT_EQUAL(NAVIGATION_SELECTED_EXPIRED,
                      navigator.sync(devices));
    TEST_ASSERT_TRUE(navigator.selected(devices)->mac[5] == 3);

    TEST_ASSERT_EQUAL(NAVIGATION_NO_CHANGE,
                      navigator.mark(devices, true, false, false));
    TEST_ASSERT_FALSE(navigator.selected(devices)->known);

    navigator.sync(devices);
    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED,
                      navigator.setFilter(DEVICE_FILTER_ALL, devices));
    TEST_ASSERT_EQUAL_UINT32(1, navigator.matchedCount(devices));
    TEST_ASSERT_EQUAL(NAVIGATION_CHANGED,
                      navigator.mark(devices, true, true, false));
    TEST_ASSERT_TRUE(navigator.selected(devices)->known);
}

void testManagementSsidParsing() {
    const uint8_t subtypes[] = {4, 5, 8};
    for (size_t i = 0; i < sizeof(subtypes); ++i) {
        uint8_t frame[45] = {};
        frame[0] = static_cast<uint8_t>(subtypes[i] << 4);
        const size_t elementOffset =
            subtypes[i] == 4 ? 24 : 24 + 12;
        frame[elementOffset] = 0;
        frame[elementOffset + 1] = 7;
        std::memcpy(frame + elementOffset + 2, "TestNet", 7);

        char ssid[33] = {};
        TEST_ASSERT_TRUE(extractManagementSsid(
            frame, elementOffset + 9, ssid, sizeof(ssid)));
        TEST_ASSERT_EQUAL_STRING("TestNet", ssid);
    }

    uint8_t malformed[45] = {};
    malformed[0] = 0x80;
    malformed[36] = 0;
    malformed[37] = 33;
    char ssid[33] = "stale";
    TEST_ASSERT_FALSE(
        extractManagementSsid(malformed, sizeof(malformed), ssid,
                              sizeof(ssid)));
    TEST_ASSERT_EQUAL_STRING("", ssid);
    TEST_ASSERT_FALSE(
        extractManagementSsid(malformed, 38, ssid, sizeof(ssid)));
    TEST_ASSERT_FALSE(extractManagementSsid(
        malformed, sizeof(malformed), ssid, sizeof(ssid) - 1));

    uint8_t maximumLength[24 + 12 + 2 + 32] = {};
    maximumLength[0] = 0x80;
    maximumLength[36] = 0;
    maximumLength[37] = 32;
    std::memset(maximumLength + 38, 'A', 32);
    TEST_ASSERT_TRUE(extractManagementSsid(
        maximumLength, sizeof(maximumLength), ssid, sizeof(ssid)));
    TEST_ASSERT_EQUAL_UINT32(32, std::strlen(ssid));
}

void testFrameDeviceMacParsing() {
    uint8_t mac[6] = {};

    uint8_t management[24] = {};
    management[0] = 0x00;
    management[10] = 0x02;
    management[15] = 0x01;
    TEST_ASSERT_TRUE(extractFrameDeviceMac(
        management, sizeof(management), mac));
    TEST_ASSERT_EQUAL_UINT8(0x02, mac[0]);
    TEST_ASSERT_EQUAL_UINT8(0x01, mac[5]);

    uint8_t dataToDs[24] = {};
    dataToDs[0] = 0x08;
    dataToDs[1] = 0x01;
    dataToDs[10] = 0x02;
    dataToDs[15] = 0x02;
    TEST_ASSERT_TRUE(extractFrameDeviceMac(
        dataToDs, sizeof(dataToDs), mac));
    TEST_ASSERT_EQUAL_UINT8(0x02, mac[0]);
    TEST_ASSERT_EQUAL_UINT8(0x02, mac[5]);

    uint8_t dataWds[30] = {};
    dataWds[0] = 0x08;
    dataWds[1] = 0x03;
    dataWds[10] = 0x02;
    dataWds[15] = 0x03;
    dataWds[24] = 0x02;
    dataWds[29] = 0x04;
    TEST_ASSERT_TRUE(extractFrameDeviceMac(
        dataWds, sizeof(dataWds), mac));
    TEST_ASSERT_EQUAL_UINT8(0x02, mac[0]);
    TEST_ASSERT_EQUAL_UINT8(0x03, mac[5]);
    TEST_ASSERT_FALSE(extractFrameTransmitterMac(
        dataWds, sizeof(dataWds) - 1, mac));

    uint8_t dataFromDs[24] = {};
    dataFromDs[0] = 0x08;
    dataFromDs[1] = 0x02;
    dataFromDs[10] = 0x02;
    dataFromDs[15] = 0x05;
    TEST_ASSERT_TRUE(extractFrameTransmitterMac(
        dataFromDs, sizeof(dataFromDs), mac));
    TEST_ASSERT_EQUAL_UINT8(0x05, mac[5]);

    uint8_t invalidVersion[24] = {};
    invalidVersion[0] = 0x09;
    TEST_ASSERT_FALSE(extractFrameTransmitterMac(
        invalidVersion, sizeof(invalidVersion), mac));

    uint8_t controlRts[16] = {};
    controlRts[0] = 0xB4;
    controlRts[10] = 0x02;
    controlRts[15] = 0x04;
    TEST_ASSERT_TRUE(extractFrameDeviceMac(
        controlRts, sizeof(controlRts), mac));
    TEST_ASSERT_EQUAL_UINT8(0x02, mac[0]);
    TEST_ASSERT_EQUAL_UINT8(0x04, mac[5]);
}

}

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(testRssiFilter);
    RUN_TEST(testDistanceEstimator);
    RUN_TEST(testStaleDeviceRiskAndRecovery);
    RUN_TEST(testCalibrationRecomputesTrackedDistance);
    RUN_TEST(testDeviceTrackingAndExpiry);
    RUN_TEST(testPacketRateSurvivesWindowRollover);
    RUN_TEST(testEvictionPrefersUnknownLowActivityDevices);
    RUN_TEST(testRiskScoreAndTimestampUnderflow);
    RUN_TEST(testAlertActivationAndQuietPeriod);
    RUN_TEST(testAlertTimersSurviveMillisRollover);
    RUN_TEST(testSettingsRecordValidationAndKnownMacSanitizing);
    RUN_TEST(testKnownMacCapacity);
    RUN_TEST(testDeviceNavigationFiltersAndMarking);
    RUN_TEST(testMarkLastAndOnlyDevices);
    RUN_TEST(testKnownFilterMarking);
    RUN_TEST(testDeviceNavigationExpiryAndSaveFailure);
    RUN_TEST(testManagementSsidParsing);
    RUN_TEST(testFrameDeviceMacParsing);
    return UNITY_END();
}
