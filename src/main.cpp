#include <Arduino.h>
#include <WiFi.h>
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ui/button_input.h"
#include "wifi/channel_hopper.h"
#include "config.h"
#include "alert/alert_controller.h"
#include "alert/alert_led.h"
#include "tracking/device_manager.h"
#include "tracking/device_navigator.h"
#include "ui/oled_ui.h"
#include "storage/persistent_settings.h"
#include "alert/risk_engine.h"
#include "core/time_utils.h"
#include "wifi/wifi_scanner.h"
#include "wifi/wifi_sniffer.h"

WiFiScanner wifiScanner(SentinelConfig::kWifiScanIntervalMs);
WiFiSniffer wifiSniffer;
ChannelHopper channelHopper;
DeviceManager deviceManager(SentinelConfig::kDeviceTimeoutMs);
ButtonInput buttons(SentinelConfig::kNextButtonPin,
                    SentinelConfig::kModeButtonPin,
                    SentinelConfig::kPrevButtonPin,
                    SentinelConfig::kMarkButtonPin,
                    SentinelConfig::kFilterButtonPin);
OledUi oledUi(SentinelConfig::kOledSdaPin, SentinelConfig::kOledSclPin,
              SentinelConfig::kOledI2cAddress);
static DeviceNavigator navigator;
static bool snifferRunning = false;
static bool scannerRunning = false;
static uint32_t initialScanStartedMs = 0;
static bool initialScanComplete = false;
static uint32_t lastStatusReportMs = 0;
static uint32_t lastSimulatorReportMs = 0;
static uint32_t lastDeviceExpireMs = 0;
static bool hasSimulatorReport = false;
static bool hasStatusReport = false;
static bool hasDeviceExpire = false;
static AlertLed alertLed;
static RiskEngine riskEngine;
static AlertController alertController;
static PersistentSettings persistentSettings;
static char simulatorCommand[SentinelConfig::kMaxSerialCommandLength + 1];
static size_t simulatorCommandLength = 0;
static bool simulatorCommandOverflow = false;
static bool forceReportRequested = false;
static constexpr uint8_t kWifiStartAttempts = 3;
static constexpr size_t kSerialWriteChunkSize = 64;

enum ReportPhase {
    REPORT_SCREEN,
    REPORT_FILTER,
    REPORT_SNIFFER,
    REPORT_DEVICES,
    REPORT_END
};

struct ReportSnapshot {
    Device devices[DeviceManager::kMaxDevices];
    RiskAssessment risks[DeviceManager::kMaxDevices];
    uint32_t timestamp;
    size_t deviceCount;
    size_t selectedIndex;
    size_t matchedCount;
    bool detailMode;
    bool initialScan;
    char selectedMac[18];
    char filterName[8];
    uint8_t channel;
    uint32_t droppedObservations;
    bool includeSniffer;
};

static ReportSnapshot reportSnapshot;
static bool reportActive = false;
static ReportPhase reportPhase = REPORT_SCREEN;
static size_t reportDeviceIndex = 0;
static char reportLine[256];
static size_t reportLineLength = 0;
static size_t reportLineOffset = 0;

struct SerialLog {
    char line[64];
    size_t length;
};

static SerialLog serialLogs[8];
static size_t serialLogHead = 0;
static size_t serialLogTail = 0;
static size_t serialLogCount = 0;
static uint32_t droppedSerialLogs = 0;

static void queueSerialLogf(const char* format, ...) {
    if (serialLogCount == sizeof(serialLogs) / sizeof(serialLogs[0])) {
        ++droppedSerialLogs;
        return;
    }

    SerialLog& log = serialLogs[serialLogTail];
    va_list args;
    va_start(args, format);
    int length = std::vsnprintf(log.line, sizeof(log.line) - 1,
                                format, args);
    va_end(args);
    if (length < 0) {
        ++droppedSerialLogs;
        return;
    }
    if (static_cast<size_t>(length) >= sizeof(log.line) - 1) {
        length = sizeof(log.line) - 2;
    }
    log.line[length++] = '\n';
    log.length = static_cast<size_t>(length);
    serialLogTail = (serialLogTail + 1) %
                    (sizeof(serialLogs) / sizeof(serialLogs[0]));
    ++serialLogCount;
}

static void flushOneSerialLog() {
    if (reportActive || serialLogCount == 0) {
        return;
    }
    const SerialLog& log = serialLogs[serialLogHead];
    if (Serial.availableForWrite() < static_cast<int>(log.length)) {
        return;
    }
    Serial.write(reinterpret_cast<const uint8_t*>(log.line), log.length);
    serialLogHead = (serialLogHead + 1) %
                    (sizeof(serialLogs) / sizeof(serialLogs[0]));
    --serialLogCount;
}

static void startWifi() {
#if IOT_SENTINEL_USE_SNIFFER
    Serial.println("Starting passive WiFi sniffer...");
    for (uint8_t attempt = 1; attempt <= kWifiStartAttempts; ++attempt) {
        snifferRunning = wifiSniffer.begin();
        if (snifferRunning) {
            Serial.printf("Passive WiFi sniffer started (attempt %u)\n",
                          (unsigned)attempt);
            break;
        }

        if (attempt < kWifiStartAttempts) {
            Serial.printf("Sniffer start attempt %u failed; restarting WiFi\n",
                          (unsigned)attempt);
            if (!WiFi.mode(WIFI_OFF)) {
                Serial.println("Unable to stop WiFi before retry");
            }
            delay(250);
        }
    }

    if (!snifferRunning) {
        Serial.println("Sniffer failed after retries; trying WiFi scanner");
    } else {
        bool hoppingStarted = false;
        for (uint8_t attempt = 0; attempt < kWifiStartAttempts; ++attempt) {
            if (channelHopper.begin(millis())) {
                hoppingStarted = true;
                break;
            }
            if (attempt + 1 < kWifiStartAttempts) {
                delay(100);
            }
        }
        if (!hoppingStarted) {
            Serial.println("Channel hopping unavailable; staying on one channel");
        }
    }
#endif

    if (!snifferRunning) {
        scannerRunning = wifiScanner.begin();
        if (!scannerRunning) {
            Serial.println("WiFi scanner initialization failed");
        } else {
            Serial.println("Using periodic WiFi scan");
        }
    }
}

static const char* trendName(RssiTrend trend) {
    if (trend == RSSI_APPROACHING) {
        return "APPROACHING";
    }
    if (trend == RSSI_MOVING_AWAY) {
        return "MOVING AWAY";
    }
    return "STABLE";
}

static const char* riskName(RiskLevel level) {
    if (level == RISK_HIGH) {
        return "HIGH";
    }
    if (level == RISK_MEDIUM) {
        return "MEDIUM";
    }
    return "LOW";
}

static void serialDeviceName(const Device& device, char name[33]) {
    if (!device.hasSSID) {
        char mac[18] = {};
        formatMac(device.mac, mac, sizeof(mac));
        std::strncpy(name, mac, 32);
        name[32] = '\0';
        return;
    }

    size_t index = 0;
    for (; index < sizeof(device.ssid) - 1 &&
           device.ssid[index] != '\0'; ++index) {
        const char value = device.ssid[index];
        if (value >= 32 && value <= 126 && value != '|' &&
            value != '\r' && value != '\n') {
            name[index] = value;
        } else {
            name[index] = '_';
        }
    }
    name[index] = '\0';
}

static size_t selectedTableIndex() {
    const Device* selected = navigator.selected(deviceManager);
    if (selected == nullptr) {
        return 0;
    }
    for (size_t i = 0; i < deviceManager.deviceCount(); ++i) {
        if (deviceManager.deviceAt(i) == selected) {
            return i;
        }
    }
    return 0;
}

static size_t selectedFilteredIndex() {
    const Device* selected = navigator.selected(deviceManager);
    if (selected == nullptr) {
        return 0;
    }
    size_t filteredIndex = 0;
    for (size_t i = 0; i < deviceManager.deviceCount(); ++i) {
        const Device* device = deviceManager.deviceAt(i);
        bool matches = navigator.filter() == DEVICE_FILTER_ALL ||
                       (navigator.filter() == DEVICE_FILTER_UNKNOWN &&
                        !device->known) ||
                       (navigator.filter() == DEVICE_FILTER_KNOWN &&
                        device->known);
        if (matches) {
            if (device == selected) {
                return filteredIndex;
            }
            ++filteredIndex;
        }
    }
    return 0;
}

static bool parseFloatToken(const char*& cursor, float& value) {
    errno = 0;
    char* end = nullptr;
    const float parsed = std::strtof(cursor, &end);
    if (end == cursor || errno == ERANGE || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    cursor = end;
    return true;
}

static bool parseUint32(const char* text, uint32_t& value) {
    if (text == nullptr || text[0] < '0' || text[0] > '9') {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(text, &end, 10);
    if (end == text || *end != '\0' || errno == ERANGE ||
        parsed > UINT32_MAX) {
        return false;
    }
    value = static_cast<uint32_t>(parsed);
    return true;
}

static const char* calibrationProfileName(CalibrationProfile profile) {
    switch (profile) {
        case CALIBRATION_DEFAULT:
            return "DEFAULT";
        case CALIBRATION_INDOOR:
            return "INDOOR_CALIBRATED";
        case CALIBRATION_CUSTOM:
            return "CUSTOM";
    }
    return "UNKNOWN";
}

static void reportCalibration() {
    const SentinelSettings& settings = persistentSettings.settings();
    queueSerialLogf("CAL: %s A=%.3f dBm n=%.4f",
                    calibrationProfileName(settings.calibrationProfile),
                    settings.rssiAtOneMeterDbm,
                    settings.pathLossExponent);
}

static void reportSettingResult(const char* setting, bool saved) {
    if (!saved) {
        queueSerialLogf("%s save failed; previous value remains active",
                        setting);
    } else if (persistentSettings.hasPersistedSettings()) {
        queueSerialLogf("%s saved to NVS", setting);
    } else {
        queueSerialLogf("%s unchanged; active in RAM, no NVS write", setting);
    }
}

static void handleSimulatorCommand(const char* command) {
    if (std::strcmp(command, "R") == 0) {
        forceReportRequested = true;
    } else if (std::strcmp(command, "M") == 0) {
        navigator.inspect();
        forceReportRequested = true;
    } else if (std::strcmp(command, "L") == 0) {
        if (navigator.detailMode()) {
            navigator.inspect();
        }
        forceReportRequested = true;
    } else if (std::strcmp(command, "N") == 0) {
        navigator.next(deviceManager);
        forceReportRequested = true;
    } else if (std::strcmp(command, "P") == 0) {
        navigator.previous(deviceManager);
        forceReportRequested = true;
    } else if (std::strcmp(command, "K") == 0) {
        const Device* device = navigator.selected(deviceManager);
        if (device == nullptr) {
            navigator.sync(deviceManager);
            oledUi.showNotice("No selection", millis());
            queueSerialLogf("No selected source");
        } else {
            const bool newKnown = !device->known;
            const bool saved = persistentSettings.setKnown(
                device->mac, newKnown, deviceManager);
            const NavigationResult result = navigator.mark(
                deviceManager, newKnown, saved, false);
            if (saved) {
                const bool durable =
                    persistentSettings.hasPersistedSettings();
                queueSerialLogf("%s: %s", durable ? "Saved" : "Applied",
                                newKnown ? "KNOWN" : "UNKNOWN");
                oledUi.showNotice(durable
                                      ? (newKnown ? "Saved: KNOWN"
                                                  : "Saved: UNKNOWN")
                                      : "RAM only",
                                  millis());
            } else {
                queueSerialLogf("Save failed");
                oledUi.showNotice("Save failed", millis());
            }
            if (result == NAVIGATION_EMPTY) {
                queueSerialLogf("List empty");
            }
        }
        forceReportRequested = true;
    } else if (std::strcmp(command, "F") == 0) {
        navigator.cycleFilter(deviceManager);
        forceReportRequested = true;
    } else if (std::strncmp(command, "C:", 2) == 0) {
        const char* args = command + 2;
        float rssi = 0.0f;
        float exponent = 0.0f;
        if (!parseFloatToken(args, rssi) || *args++ != ',' ||
            !parseFloatToken(args, exponent) || *args != '\0' ||
            !PersistentSettingsRecord::validCalibration(rssi, exponent)) {
            queueSerialLogf("Invalid calibration value");
        } else {
            const bool saved = persistentSettings.setCalibration(
                rssi, exponent, CALIBRATION_CUSTOM, deviceManager);
            reportSettingResult("Calibration", saved);
            if (saved) {
                reportCalibration();
                forceReportRequested = true;
            }
        }
    } else if (std::strcmp(command, "CAL:DEFAULT") == 0) {
        const bool saved = persistentSettings.setCalibrationProfile(
            CALIBRATION_DEFAULT, deviceManager);
        reportSettingResult("DEFAULT calibration", saved);
        if (saved) {
            reportCalibration();
            forceReportRequested = true;
        }
    } else if (std::strcmp(command, "CAL:INDOOR") == 0) {
        const bool saved = persistentSettings.setCalibrationProfile(
            CALIBRATION_INDOOR, deviceManager);
        reportSettingResult("INDOOR calibration", saved);
        if (saved) {
            reportCalibration();
            forceReportRequested = true;
        }
    } else if (std::strcmp(command, "CAL:SHOW") == 0) {
        reportCalibration();
    } else if (command[0] == 'Q') {
        uint32_t quietMs = 0;
        if (parseUint32(command + 1, quietMs)) {
            const bool saved =
                persistentSettings.setAlertQuietPeriod(quietMs);
            reportSettingResult("Alert quiet period", saved);
            if (saved) {
                alertController.setQuietPeriod(quietMs);
            }
        } else {
            queueSerialLogf("Invalid quiet-period command");
        }
    } else if (std::strcmp(command, "E0") == 0 ||
               std::strcmp(command, "E1") == 0) {
        const bool enabled = command[1] == '1';
        const bool saved = persistentSettings.setLedEnabled(enabled);
        reportSettingResult("Alert LED setting", saved);
        if (saved) {
            forceReportRequested = true;
        }
    } else {
        queueSerialLogf("Unknown command");
    }
}

static void readSimulatorCommands() {
    size_t bytesRead = 0;
    while (Serial.available() > 0 && bytesRead < 64) {
        ++bytesRead;
        const char value = (char)Serial.read();
        if (value == '\n' || value == '\r') {
            if (simulatorCommandOverflow) {
                queueSerialLogf("Command too long; discarded");
            } else if (simulatorCommandLength > 0) {
                simulatorCommand[simulatorCommandLength] = '\0';
                handleSimulatorCommand(simulatorCommand);
            }
            simulatorCommandLength = 0;
            simulatorCommandOverflow = false;
        } else if (simulatorCommandOverflow) {
            continue;
        } else if (simulatorCommandLength <
                   SentinelConfig::kMaxSerialCommandLength) {
            simulatorCommand[simulatorCommandLength++] = value;
        } else {
            simulatorCommandOverflow = true;
        }
    }
}

static void beginReport(uint32_t now) {
    reportSnapshot.timestamp = now;
    reportSnapshot.deviceCount = deviceManager.deviceCount();
    reportSnapshot.selectedIndex = selectedTableIndex();
    reportSnapshot.matchedCount = navigator.matchedCount(deviceManager);
    reportSnapshot.detailMode = navigator.detailMode();
    reportSnapshot.initialScan = !initialScanComplete;
    std::strncpy(reportSnapshot.filterName, navigator.filterName(),
                 sizeof(reportSnapshot.filterName) - 1);
    reportSnapshot.filterName[sizeof(reportSnapshot.filterName) - 1] = '\0';
    std::strncpy(reportSnapshot.selectedMac, "none",
                 sizeof(reportSnapshot.selectedMac) - 1);

    const Device* selected = navigator.selected(deviceManager);
    if (selected != nullptr) {
        formatMac(selected->mac, reportSnapshot.selectedMac,
                  sizeof(reportSnapshot.selectedMac));
    }
    for (size_t i = 0; i < reportSnapshot.deviceCount; ++i) {
        reportSnapshot.devices[i] = *deviceManager.deviceAt(i);
        reportSnapshot.risks[i] = riskEngine.evaluate(
            reportSnapshot.devices[i], reportSnapshot.timestamp);
    }
    reportSnapshot.includeSniffer = snifferRunning;
    reportSnapshot.channel = channelHopper.currentChannel();
    reportSnapshot.droppedObservations = wifiSniffer.droppedCount();
    reportDeviceIndex = 0;
    reportPhase = REPORT_SCREEN;
    reportActive = true;
    reportLineLength = 0;
    reportLineOffset = 0;
    lastSimulatorReportMs = now;
    hasSimulatorReport = true;
}

static void finishReportLine() {
    reportLineLength = 0;
    reportLineOffset = 0;
    switch (reportPhase) {
        case REPORT_SCREEN:
            reportPhase = REPORT_FILTER;
            break;
        case REPORT_FILTER:
            reportPhase = REPORT_SNIFFER;
            break;
        case REPORT_SNIFFER:
            reportPhase = REPORT_DEVICES;
            break;
        case REPORT_DEVICES:
            ++reportDeviceIndex;
            break;
        case REPORT_END:
            reportActive = false;
            break;
    }
}

static bool prepareReportLine() {
    int length = 0;
    while (true) {
        switch (reportPhase) {
            case REPORT_SCREEN:
                length = std::snprintf(
                    reportLine, sizeof(reportLine),
                    "@SCREEN|%lu|%u|%u|%u|%u\n",
                    static_cast<unsigned long>(reportSnapshot.timestamp),
                    static_cast<unsigned>(reportSnapshot.deviceCount),
                    static_cast<unsigned>(reportSnapshot.selectedIndex),
                    reportSnapshot.detailMode ? 1U : 0U,
                    reportSnapshot.initialScan ? 1U : 0U);
                break;
            case REPORT_FILTER:
                length = std::snprintf(
                    reportLine, sizeof(reportLine), "@FILTER|%s|%u|%s\n",
                    reportSnapshot.filterName,
                    static_cast<unsigned>(reportSnapshot.matchedCount),
                    reportSnapshot.selectedMac);
                break;
            case REPORT_SNIFFER:
                if (!reportSnapshot.includeSniffer) {
                    reportPhase = REPORT_DEVICES;
                    continue;
                }
                length = std::snprintf(
                    reportLine, sizeof(reportLine),
                    "@SNIFFER|CH%u|DROPPED%lu\n",
                    static_cast<unsigned>(reportSnapshot.channel),
                    static_cast<unsigned long>(
                        reportSnapshot.droppedObservations));
                break;
            case REPORT_DEVICES: {
                if (reportDeviceIndex >= reportSnapshot.deviceCount) {
                    reportPhase = REPORT_END;
                    continue;
                }
                const Device& device =
                    reportSnapshot.devices[reportDeviceIndex];
                const RiskAssessment& risk =
                    reportSnapshot.risks[reportDeviceIndex];
                char mac[18] = {};
                char name[33] = {};
                formatMac(device.mac, mac, sizeof(mac));
                serialDeviceName(device, name);
                uint32_t age = 0;
                if (!SentinelTime::elapsed(reportSnapshot.timestamp,
                                           device.lastSeen, age)) {
                    age = UINT32_MAX;
                }
                const float distance =
                    device.hasDistanceEstimate &&
                            !isDeviceStale(device,
                                           reportSnapshot.timestamp)
                        ? device.distanceMeters
                        : -1.0f;
                length = std::snprintf(
                    reportLine, sizeof(reportLine),
                    "@DEVICE|%u|%u|%s|%s|%d|%.1f|%d|%lu|%lu|%lu|%.1f|%s|%u|%s|%u|%u|%u|%lu|%lu|%lu\n",
                    static_cast<unsigned>(reportDeviceIndex),
                    device.known ? 1U : 0U, mac, name, device.rawRSSI,
                    device.filteredRSSI, device.channel,
                    static_cast<unsigned long>(device.packetCount),
                    static_cast<unsigned long>(device.seenCount),
                    static_cast<unsigned long>(age / 1000U), distance,
                    trendName(device.rssiTrend),
                    static_cast<unsigned>(device.packetsPerMinute),
                    riskName(risk.level), static_cast<unsigned>(risk.score),
                    static_cast<unsigned>(device.lastFrameType),
                    static_cast<unsigned>(device.frameSubtype),
                    static_cast<unsigned long>(device.beaconCount),
                    static_cast<unsigned long>(device.probeRequestCount),
                    static_cast<unsigned long>(device.probeResponseCount));
                break;
            }
            case REPORT_END:
                length = std::snprintf(reportLine, sizeof(reportLine),
                                       "@END\n");
                break;
        }
        if (length <= 0 ||
            static_cast<size_t>(length) >= sizeof(reportLine)) {
            reportLineLength = 0;
            return false;
        }
        reportLineLength = static_cast<size_t>(length);
        reportLineOffset = 0;
        return true;
    }
}

static void sendSimulatorData(uint32_t now) {
    uint32_t elapsed = 0;
    const bool due = forceReportRequested || (!reportActive &&
        (!hasSimulatorReport ||
         (SentinelTime::elapsed(now, lastSimulatorReportMs, elapsed) &&
          elapsed >= SentinelConfig::kSerialReportIntervalMs)));
    if (!reportActive && due) {
        forceReportRequested = false;
        beginReport(now);
    }
    if (!reportActive) {
        return;
    }

    if (reportLineLength == 0 && !prepareReportLine()) {
        reportActive = false;
        queueSerialLogf("Serial report formatting failed");
        return;
    }

    const int available = Serial.availableForWrite();
    if (available <= 0) {
        return;
    }
    size_t chunk = reportLineLength - reportLineOffset;
    if (chunk > static_cast<size_t>(available)) {
        chunk = static_cast<size_t>(available);
    }
    if (chunk > kSerialWriteChunkSize) {
        chunk = kSerialWriteChunkSize;
    }
    const size_t written = Serial.write(
        reinterpret_cast<const uint8_t*>(reportLine + reportLineOffset),
        chunk);
    reportLineOffset += written;
    if (reportLineOffset == reportLineLength) {
        finishReportLine();
    }
}

static void readWifi() {
    if (snifferRunning) {
        channelHopper.update(static_cast<uint32_t>(millis()));
        uint16_t skippedChannels = 0;
        if (channelHopper.takeSkippedChannelStatus(skippedChannels)) {
            queueSerialLogf("Skipped unsupported Wi-Fi channel mask 0x%04X",
                            static_cast<unsigned>(skippedChannels));
        }

        RadioObservation observation;
        size_t count = 0;
        while (count < WiFiSniffer::kQueueCapacity &&
               wifiSniffer.popObservation(observation)) {
            deviceManager.update(observation);
            count++;
        }
    }

    if (scannerRunning) {
        if (wifiScanner.update()) {
            const RadioObservation* observations = wifiScanner.observations();
            for (size_t i = 0; i < wifiScanner.observationCount(); i++) {
                deviceManager.update(observations[i]);
            }
        }
        WiFiScanEvent event = WIFI_SCAN_EVENT_NONE;
        int errorCode = 0;
        if (wifiScanner.takeEvent(event, errorCode)) {
            if (event == WIFI_SCAN_EVENT_FAILED) {
                queueSerialLogf("Wi-Fi scan failed (%d)", errorCode);
            } else if (event == WIFI_SCAN_EVENT_EMPTY) {
                queueSerialLogf("No Wi-Fi networks found");
            }
        }
    }
}

static bool updateButtons(uint32_t now) {
    const ButtonEvents events = buttons.update(now);

    if (events.nextPressed) {
        navigator.next(deviceManager);
    }
    if (events.prevPressed) {
        navigator.previous(deviceManager);
    }
    if (events.modePressed) {
        navigator.inspect();
    }
    if (events.markPressed) {
        const Device* device = navigator.selected(deviceManager);
        if (device == nullptr) {
            navigator.sync(deviceManager);
            oledUi.showNotice("Source left the list", now);
        } else {
            const bool newKnown = !device->known;
            const bool saved = persistentSettings.setKnown(
                device->mac, newKnown, deviceManager);
            navigator.mark(deviceManager, newKnown, saved, false);
            if (saved) {
                const bool durable =
                    persistentSettings.hasPersistedSettings();
                oledUi.showNotice(
                    durable ? (newKnown ? "Saved: KNOWN"
                                        : "Saved: UNKNOWN")
                            : "RAM only",
                    now);
            } else {
                oledUi.showNotice("Save failed", now);
            }
        }
    }
    if (events.filterPressed) {
        navigator.cycleFilter(deviceManager);
    }
    return events.nextPressed || events.modePressed || events.prevPressed ||
           events.markPressed || events.filterPressed;
}

static void updateAlert(uint32_t now, bool initialScan) {
    bool highRiskFound = false;

    for (size_t i = 0; !initialScan &&
                       i < deviceManager.deviceCount(); i++) {
        const Device* device = deviceManager.deviceAt(i);
        const RiskAssessment risk = riskEngine.evaluate(*device, now);
        if (risk.level == RISK_HIGH) {
            highRiskFound = true;
            break;
        }
    }

    const bool alertActive = alertController.update(highRiskFound, now);
    const bool ledOn = alertLed.update(
        alertActive, persistentSettings.settings().ledEnabled, now);
    digitalWrite(SentinelConfig::kAlertLedPin, ledOn ? HIGH : LOW);
}

static void printStatus(uint32_t now) {
    if (hasStatusReport &&
        !SentinelTime::hasElapsed(now, lastStatusReportMs,
                                  SentinelConfig::kSerialStatusReportIntervalMs)) {
        return;
    }

    queueSerialLogf("Status: %s tracked=%u alert=%s drops=%lu log-drops=%lu",
                    snifferRunning ? "sniffer" : "scanner",
                    static_cast<unsigned>(deviceManager.deviceCount()),
                    alertController.active() ? "active" : "inactive",
                    static_cast<unsigned long>(
                        snifferRunning ? wifiSniffer.droppedCount() : 0),
                    static_cast<unsigned long>(droppedSerialLogs));
    lastStatusReportMs = now;
    hasStatusReport = true;
}

void setup() {
    pinMode(SentinelConfig::kAlertLedPin, OUTPUT);
    digitalWrite(SentinelConfig::kAlertLedPin, LOW);

    Serial.begin(SentinelConfig::kSerialBaudRate);
    delay(1000);

    if (!persistentSettings.begin(deviceManager)) {
        Serial.println("NVS unavailable; using runtime defaults");
    }
    alertController.setQuietPeriod(
        persistentSettings.settings().alertQuietPeriodMs);

    startWifi();
    digitalWrite(SentinelConfig::kAlertLedPin, LOW);
    buttons.begin();
    if (!oledUi.begin()) {
        Serial.println("OLED initialization failed; continuing without display");
    }
    initialScanStartedMs = millis();
    Serial.println("\n**** IoT Sentinel started ****\n");
}

void loop() {
    const uint32_t buttonTime = static_cast<uint32_t>(millis());
    const bool buttonPressed = updateButtons(buttonTime);
    if (buttonPressed) {
        forceReportRequested = true;
    }
    readSimulatorCommands();
    readWifi();

    const uint32_t now = static_cast<uint32_t>(millis());
    bool initialScanJustCompleted = false;
    if (!initialScanComplete &&
        SentinelTime::hasElapsed(now, initialScanStartedMs,
                                 SentinelConfig::kInitialDiscoveryPeriodMs)) {
        initialScanComplete = true;
        initialScanJustCompleted = true;
    }
    navigator.sync(deviceManager);
    if (!hasDeviceExpire ||
        SentinelTime::hasElapsed(now, lastDeviceExpireMs,
                                 SentinelConfig::kDeviceExpireIntervalMs)) {
        deviceManager.expire(now);
        if (navigator.hasSelection() &&
            navigator.selected(deviceManager) == nullptr) {
            navigator.sync(deviceManager);
            oledUi.showNotice("Source left the list", now);
        } else {
            navigator.sync(deviceManager);
        }
        lastDeviceExpireMs = now;
        hasDeviceExpire = true;
    }
    updateAlert(now, !initialScanComplete);
    oledUi.update(deviceManager, selectedFilteredIndex(),
                  navigator.detailMode(), now, navigator.filter(),
                  navigator.matchedCount(deviceManager),
                  selectedTableIndex(),
                  buttonPressed || initialScanJustCompleted,
                  !initialScanComplete);
    sendSimulatorData(now);
    printStatus(now);
    flushOneSerialLog();
}
