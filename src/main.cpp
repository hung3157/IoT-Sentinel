#include <Arduino.h>
#include <cstring>

#include "button_input.h"
#include "channel_hopper.h"
#include "config.h"
#include "alert_controller.h"
#include "device_manager.h"
#include "oled_ui.h"
#include "persistent_settings.h"
#include "risk_engine.h"
#include "wifi_scanner.h"
#include "wifi_sniffer.h"

WiFiScanner wifiScanner(SentinelConfig::kWifiScanIntervalMs);
WiFiSniffer wifiSniffer;
ChannelHopper channelHopper;
DeviceManager deviceManager(SentinelConfig::kDeviceTimeoutMs);
ButtonInput buttons(SentinelConfig::kNextButtonPin,
                    SentinelConfig::kModeButtonPin);
OledUi oledUi(SentinelConfig::kOledSdaPin, SentinelConfig::kOledSclPin,
              SentinelConfig::kOledI2cAddress);
static size_t selectedDevice = 0;
static bool detailMode = false;
static bool snifferRunning = false;
static bool scannerRunning = false;
static unsigned long lastStatusReportMs = 0;
static unsigned long lastSimulatorReportMs = 0;
static unsigned long lastDeviceExpireMs = 0;
static RiskEngine riskEngine;
static AlertController alertController;
static PersistentSettings persistentSettings;
static char simulatorCommand[64];
static size_t simulatorCommandLength = 0;

static void startWifi() {
#if IOT_SENTINEL_USE_SNIFFER
    Serial.println("Starting passive WiFi sniffer...");
    snifferRunning = wifiSniffer.begin();
    if (snifferRunning && !channelHopper.begin(millis())) {
        Serial.println("Channel hopping unavailable; staying on one channel");
    }
    if (!snifferRunning) {
        Serial.println("Sniffer failed; trying WiFi scanner instead");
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

static void handleSimulatorCommand(const char* command) {
    if (command[0] == 'R') {
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'M') {
        detailMode = !detailMode;
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'L') {
        detailMode = false;
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'N' && deviceManager.deviceCount() > 0) {
        selectedDevice++;
        if (selectedDevice >= deviceManager.deviceCount()) {
            selectedDevice = 0;
        }
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'P' && deviceManager.deviceCount() > 0) {
        if (selectedDevice == 0) {
            selectedDevice = deviceManager.deviceCount() - 1;
        } else {
            selectedDevice--;
        }
        lastSimulatorReportMs = 0;
    } else if (command[0] == 'K' && deviceManager.deviceCount() > 0) {
        const Device* device = deviceManager.deviceAt(selectedDevice);
        persistentSettings.setKnown(device->mac, !device->known,
                                    deviceManager);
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

    Serial.printf("@SCREEN|%lu|%u|%u|%u\n",
                  now,
                  (unsigned)deviceManager.deviceCount(),
                  (unsigned)selectedDevice,
                  detailMode ? 1U : 0U);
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
        int count = 0;
        while (count < 16 && wifiSniffer.popObservation(observation)) {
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

static void updateButtons(unsigned long now) {
    const ButtonEvents events = buttons.update(now);

    if (events.nextPressed && deviceManager.deviceCount() > 0) {
        selectedDevice++;
        if (selectedDevice >= deviceManager.deviceCount()) {
            selectedDevice = 0;
        }
    }

    if (events.modePressed) {
        detailMode = !detailMode;
    }

    if (deviceManager.deviceCount() == 0) {
        selectedDevice = 0;
    } else if (selectedDevice >= deviceManager.deviceCount()) {
        selectedDevice = deviceManager.deviceCount() - 1;
    }
}

static void updateAlert(unsigned long now) {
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
    if (persistentSettings.settings().ledEnabled && alertActive) {
        digitalWrite(SentinelConfig::kAlertLedPin, HIGH);
    } else {
        digitalWrite(SentinelConfig::kAlertLedPin, LOW);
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
    Serial.begin(115200);
    delay(1000);

    if (!persistentSettings.begin(deviceManager)) {
        Serial.println("NVS unavailable; using runtime defaults");
    }
    alertController.setQuietPeriod(
        persistentSettings.settings().alertQuietPeriodMs);

    startWifi();
    buttons.begin();
    pinMode(SentinelConfig::kAlertLedPin, OUTPUT);
    if (!oledUi.begin()) {
        Serial.println("OLED initialization failed; continuing without display");
    }
    Serial.println("\n**** IoT Sentinel started ****\n");
}

void loop() {
    readSimulatorCommands();
    readWifi();

    const unsigned long now = millis();
    if (now - lastDeviceExpireMs >=
        SentinelConfig::kDeviceExpireIntervalMs) {
        deviceManager.expire(now);
        lastDeviceExpireMs = now;
    }
    updateButtons(now);
    updateAlert(now);
    oledUi.update(deviceManager, selectedDevice, detailMode, now);
    sendSimulatorData(now);
    printStatus(now);
}
