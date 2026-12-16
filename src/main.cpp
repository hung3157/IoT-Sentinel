#include <Arduino.h>
#include <WiFi.h>
#include <cstring>

#include "ui/button_input.h"
#include "wifi/channel_hopper.h"
#include "config.h"
#include "alert/alert_controller.h"
#include "tracking/device_manager.h"
#include "tracking/device_navigator.h"
#include "ui/oled_ui.h"
#include "storage/persistent_settings.h"
#include "alert/risk_engine.h"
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
static unsigned long initialScanStartedMs = 0;
static bool initialScanComplete = false;
static unsigned long lastStatusReportMs = 0;
static unsigned long lastSimulatorReportMs = 0;
static unsigned long lastDeviceExpireMs = 0;
static unsigned long lastAlertLedToggleMs = 0;
static bool alertLedBlinkActive = false;
static bool alertLedOn = false;
static RiskEngine riskEngine;
static AlertController alertController;
static PersistentSettings persistentSettings;
static char simulatorCommand[64];
static size_t simulatorCommandLength = 0;
static constexpr uint8_t kWifiStartAttempts = 3;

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

static const char* riskReasonName(uint32_t reasons) {
    if (reasons & RISK_REASON_STRONG_RSSI) {
        return "STRONG_RSSI";
    }
    if (reasons & RISK_REASON_APPROACHING) {
        return "APPROACHING";
    }
    if (reasons & RISK_REASON_PERSISTENT) {
        return "PERSISTENT";
    }
    if (reasons & RISK_REASON_HIGH_ACTIVITY) {
        return "HIGH_ACTIVITY";
    }
    if (reasons & RISK_REASON_UNKNOWN) {
        return "UNKNOWN";
    }
    return "NORMAL";
}

static String serialDeviceName(const Device& device) {
    if (!device.hasSSID) {
        char mac[18];
        formatMac(device.mac, mac, sizeof(mac));
        return String(mac);
    }

    String name;
    for (size_t i = 0; i < strlen(device.ssid); i++) {
        const char value = device.ssid[i];
        if (value >= 32 && value <= 126 && value != '|') {
            name += value;
        } else {
            name += '_';
        }
    }
    return name;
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

static void handleSimulatorCommand(const char* command) {
    if (command[0] == 'R') {
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'M') {
        navigator.inspect();
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'L') {
        if (navigator.detailMode()) {
            navigator.inspect();
        }
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'N') {
        navigator.next(deviceManager);
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'P') {
        navigator.previous(deviceManager);
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'K') {
        const Device* device = navigator.selected(deviceManager);
        if (device == nullptr) {
            navigator.sync(deviceManager);
            Serial.println("Source left the list");
        } else {
            const bool newKnown = !device->known;
            const bool saved = persistentSettings.setKnown(
                device->mac, newKnown, deviceManager);
            const NavigationResult result = navigator.mark(
                deviceManager, newKnown, saved, false);
            if (saved) {
                Serial.printf("Saved: %s\n",
                              newKnown ? "KNOWN" : "UNKNOWN");
                oledUi.showNotice(
                    newKnown ? "Saved: KNOWN" : "Saved: UNKNOWN", millis());
            } else {
                Serial.println("Save failed");
                oledUi.showNotice("Save failed", millis());
            }
            if (result == NAVIGATION_EMPTY) {
                Serial.println("List empty");
            }
        }
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'F') {
        navigator.cycleFilter(deviceManager);
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'C') {
        float rssi = -50.0f;
        float exponent = 2.0f;
        const char* args = command + 1;
        if (args[0] == ':') {
            ++args;
        }
        if (sscanf(args, "%f,%f", &rssi, &exponent) == 2 &&
            rssi < 0.0f && exponent > 0.0f &&
            exponent <= 10.0f) {
            persistentSettings.settings().rssiAtOneMeterDbm = rssi;
            persistentSettings.settings().pathLossExponent = exponent;
            if (!persistentSettings.save(deviceManager)) {
                Serial.println("Failed to save calibration");
                return;
            }
            Serial.printf("Calibration saved: RSSI1m=%.1f n=%.2f\n",
                          rssi, exponent);
        } else {
            Serial.println("Invalid calibration value");
        }
    } else if (command[0] == 'Q') {
        unsigned long quietMs = 60000;
        if (sscanf(command + 1, "%lu", &quietMs) == 1) {
            persistentSettings.settings().alertQuietPeriodMs = quietMs;
            alertController.setQuietPeriod(quietMs);
            persistentSettings.save(deviceManager);
            Serial.printf("Alert quiet period saved: %lu ms\n", quietMs);
        }
    } else if (command[0] == 'E') {
        int enabled = 1;
        if (sscanf(command + 1, "%d", &enabled) == 1) {
            persistentSettings.settings().ledEnabled = enabled != 0;
            persistentSettings.save(deviceManager);
            Serial.printf("Alert LED %s\n",
                          persistentSettings.settings().ledEnabled
                              ? "enabled" : "disabled");
        }
    } else {
        Serial.println("Unknown simulator command");
    }
}

static void readSimulatorCommands() {
    while (Serial.available() > 0) {
        const char value = (char)Serial.read();
        if (value == '\n' || value == '\r') {
            if (simulatorCommandLength > 0) {
                simulatorCommand[simulatorCommandLength] = '\0';
                handleSimulatorCommand(simulatorCommand);
                simulatorCommandLength = 0;
            }
        } else if (simulatorCommandLength < sizeof(simulatorCommand) - 1) {
            simulatorCommand[simulatorCommandLength++] = value;
        }
    }
}

static void sendSimulatorData(unsigned long now) {
    if (now - lastSimulatorReportMs < 1000UL) {
        return;
    }

    Serial.printf("@SCREEN|%lu|%u|%u|%u|%u\n",
                  now,
                  (unsigned)deviceManager.deviceCount(),
                  (unsigned)selectedTableIndex(),
                  navigator.detailMode() ? 1U : 0U,
                  initialScanComplete ? 0U : 1U);
    char selectedMac[18] = "none";
    if (navigator.selected(deviceManager) != nullptr) {
        formatMac(navigator.selected(deviceManager)->mac,
                  selectedMac, sizeof(selectedMac));
    }
    Serial.printf("@FILTER|%s|%u|%s\n",
                  navigator.filterName(),
                  (unsigned)navigator.matchedCount(deviceManager),
                  selectedMac);
    if (snifferRunning) {
        Serial.printf("@SNIFFER|CH%u|DROPPED%lu\n",
                      (unsigned)channelHopper.currentChannel(),
                      (unsigned long)wifiSniffer.droppedCount());
    }
    for (size_t i = 0; i < deviceManager.deviceCount(); i++) {
        const Device* device = deviceManager.deviceAt(i);
        const RiskAssessment risk = riskEngine.evaluate(*device, now);
        const String name = serialDeviceName(*device);
        char mac[18];
        formatMac(device->mac, mac, sizeof(mac));
        Serial.printf(
            "@DEVICE|%u|%u|%s|%s|%d|%.1f|%d|%lu|%lu|%lu|%.1f|%s|%u|%s|%u|%u|%u|%lu|%lu|%lu\n",
            (unsigned)i,
            device->known ? 1U : 0U,
            mac,
            name.c_str(),
            device->rawRSSI,
            device->filteredRSSI,
            device->channel,
            (unsigned long)device->packetCount,
            device->seenCount,
            (now - device->lastSeen) / 1000UL,
            device->hasDistanceEstimate ? device->distanceMeters : -1.0f,
            trendName(device->rssiTrend),
            (unsigned)device->packetsPerMinute,
            riskName(risk.level),
            (unsigned)risk.score,
            (unsigned)device->lastFrameType,
            (unsigned)device->frameSubtype,
            (unsigned long)device->beaconCount,
            (unsigned long)device->probeRequestCount,
            (unsigned long)device->probeResponseCount);
    }
    Serial.println("@END");
    lastSimulatorReportMs = now;
}

static void readWifi() {
    if (snifferRunning) {
        channelHopper.update(millis());

        RadioObservation observation;
        size_t count = 0;
        while (count < WiFiSniffer::kQueueCapacity &&
               wifiSniffer.popObservation(observation)) {
            deviceManager.update(observation);
            count++;
        }
    }

    if (scannerRunning && wifiScanner.update()) {
        const RadioObservation* observations = wifiScanner.observations();
        for (size_t i = 0; i < wifiScanner.observationCount(); i++) {
            deviceManager.update(observations[i]);
            WiFiScanner::printObservation(observations[i]);
        }
    }
}

static bool updateButtons(unsigned long now) {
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
                oledUi.showNotice(
                    newKnown ? "Saved: KNOWN" : "Saved: UNKNOWN", now);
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

static void updateAlert(unsigned long now, bool initialScan) {
    bool highRiskFound = false;

    for (size_t i = 0; i < deviceManager.deviceCount(); i++) {
        const Device* device = deviceManager.deviceAt(i);
        const RiskAssessment risk = riskEngine.evaluate(*device, now);
        if (risk.level == RISK_HIGH) {
            highRiskFound = true;
            break;
        }
    }

    const bool alertActive = alertController.update(highRiskFound, now);
    if (initialScan) {
        digitalWrite(SentinelConfig::kAlertLedPin, HIGH);
        alertLedBlinkActive = false;
        alertLedOn = true;
        return;
    }

    if (!persistentSettings.settings().ledEnabled ||
        !alertActive || !highRiskFound) {
        digitalWrite(SentinelConfig::kAlertLedPin, LOW);
        alertLedBlinkActive = false;
        alertLedOn = false;
        return;
    }

    if (!alertLedBlinkActive) {
        alertLedBlinkActive = true;
        alertLedOn = true;
        lastAlertLedToggleMs = now;
        digitalWrite(SentinelConfig::kAlertLedPin, HIGH);
        return;
    }

    if (now - lastAlertLedToggleMs >=
        SentinelConfig::kAlertLedBlinkMs) {
        alertLedOn = !alertLedOn;
        lastAlertLedToggleMs = now;
        digitalWrite(SentinelConfig::kAlertLedPin,
                      alertLedOn ? HIGH : LOW);
    }
}

static void indicateStartup() {
    for (uint8_t blink = 0; blink < 3; ++blink) {
        digitalWrite(SentinelConfig::kAlertLedPin, HIGH);
        delay(SentinelConfig::kStartupLedBlinkMs);
        digitalWrite(SentinelConfig::kAlertLedPin, LOW);
        delay(SentinelConfig::kStartupLedBlinkMs);
    }
}

static void printStatus(unsigned long now) {
    if (now - lastStatusReportMs < 10000UL) {
        return;
    }

    if (snifferRunning) {
        Serial.printf("Sniffer queue drops: %lu\n",
                      (unsigned long)wifiSniffer.droppedCount());
    }

    for (size_t i = 0; i < deviceManager.deviceCount(); i++) {
        const Device* device = deviceManager.deviceAt(i);
        const RiskAssessment risk = riskEngine.evaluate(*device, now);
        char mac[18];
        formatMac(device->mac, mac, sizeof(mac));
        Serial.printf(
            "%s RSSI raw=%d avg=%.1f dBm CH=%d packets=%lu "
            "rate=%u/min age=%lus trend=%s risk=%s(%u) reason=%s\n",
            mac,
            device->rawRSSI, device->filteredRSSI,
            device->channel,
            (unsigned long)device->packetCount,
            device->packetsPerMinute,
            (now - device->lastSeen) / 1000UL,
            trendName(device->rssiTrend),
            riskName(risk.level), risk.score,
            riskReasonName(risk.reasons));
    }

    lastStatusReportMs = now;
}

void setup() {
    pinMode(SentinelConfig::kAlertLedPin, OUTPUT);
    digitalWrite(SentinelConfig::kAlertLedPin, LOW);
    indicateStartup();

    Serial.begin(115200);
    delay(1000);

    if (!persistentSettings.begin(deviceManager)) {
        Serial.println("NVS unavailable; using runtime defaults");
    }
    alertController.setQuietPeriod(
        persistentSettings.settings().alertQuietPeriodMs);

    startWifi();
    digitalWrite(SentinelConfig::kAlertLedPin, HIGH);
    buttons.begin();
    if (!oledUi.begin()) {
        Serial.println("OLED initialization failed; continuing without display");
    }
    initialScanStartedMs = millis();
    Serial.println("\n**** IoT Sentinel started ****\n");
}

void loop() {
    const bool buttonPressed = updateButtons(millis());
    readSimulatorCommands();
    readWifi();

    const unsigned long now = millis();
    bool initialScanJustCompleted = false;
    if (!initialScanComplete &&
        now - initialScanStartedMs >=
            SentinelConfig::kInitialDiscoveryPeriodMs) {
        initialScanComplete = true;
        initialScanJustCompleted = true;
    }
    navigator.sync(deviceManager);
    if (now - lastDeviceExpireMs >=
        SentinelConfig::kDeviceExpireIntervalMs) {
        deviceManager.expire(now);
        if (navigator.hasSelection() &&
            navigator.selected(deviceManager) == nullptr) {
            navigator.sync(deviceManager);
            oledUi.showNotice("Source left the list", now);
        } else {
            navigator.sync(deviceManager);
        }
        lastDeviceExpireMs = now;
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
}
