#include <algorithm>
#include <cstring>
#include <iostream>
#include <string>

#include "alert/alert_controller.h"
#include "alert/alert_led.h"
#include "alert/risk_engine.h"
#include "config.h"
#include "tracking/device_manager.h"
#include "tracking/device_navigator.h"

namespace {

struct Simulation {
    DeviceManager devices;
    DeviceNavigator navigator;
    RiskEngine riskEngine;
    AlertController alertController;
    AlertLed alertLed;
    unsigned long now;
    bool alertActive;

    Simulation()
        : devices(SentinelConfig::kDeviceTimeoutMs),
          now(1000),
          alertActive(false) {}
};

const char* riskLabel(RiskLevel level) {
    switch (level) {
        case RISK_LOW:
            return "LOW";
        case RISK_MEDIUM:
            return "MEDIUM";
        case RISK_HIGH:
            return "HIGH";
    }
    return "UNKNOWN";
}

const char* trendLabel(RssiTrend trend) {
    switch (trend) {
        case RSSI_APPROACHING:
            return "APPROACHING";
        case RSSI_STABLE:
            return "STABLE";
        case RSSI_MOVING_AWAY:
            return "MOVING AWAY";
    }
    return "UNKNOWN";
}

size_t selectedFilteredIndex(const Simulation& simulation) {
    const Device* selected = simulation.navigator.selected(simulation.devices);
    size_t filteredIndex = 0;
    for (size_t i = 0; selected != nullptr &&
                       i < simulation.devices.deviceCount(); ++i) {
        const Device* device = simulation.devices.deviceAt(i);
        const bool matches =
            simulation.navigator.filter() == DEVICE_FILTER_ALL ||
            (simulation.navigator.filter() == DEVICE_FILTER_UNKNOWN &&
             !device->known) ||
            (simulation.navigator.filter() == DEVICE_FILTER_KNOWN &&
             device->known);
        if (!matches) {
            continue;
        }
        if (device == selected) {
            return filteredIndex;
        }
        ++filteredIndex;
    }
    return 0;
}

void renderOledMock(const Simulation& simulation) {
    const DeviceManager& devices = simulation.devices;
    const DeviceNavigator& navigator = simulation.navigator;
    std::cout << "\n+----------- OLED MOCK 128x64 -----------+\n";

    if (simulation.now < SentinelConfig::kInitialDiscoveryPeriodMs) {
        std::cout << "INITIAL WIFI SCAN\n"
                  << "--------------------------------\n"
                  << "Collecting devices...\n"
                  << "Found: " << devices.deviceCount() << "\n"
                  << "Please wait\n";
    } else if (navigator.detailMode() && navigator.selected(devices) != nullptr) {
        const Device& device = *navigator.selected(devices);
        const RiskAssessment risk =
            simulation.riskEngine.evaluate(device, simulation.now);
        char mac[18];
        formatMac(device.mac, mac, sizeof(mac));
        const char* role =
            device.beaconCount > 0 || device.probeResponseCount > 0
                ? "AP?"
                : (device.probeRequestCount > 0 ? "CLIENT?" : "UNKNOWN");
        std::cout << (device.known ? "KNOWN " : "UNKNOWN ")
                  << "ROLE " << role << "\n";
        std::cout << "SSID: "
                  << (device.hasSSID ? device.ssid : "--") << "\n";
        std::cout << "MAC " << mac << "\n";
        std::cout << "R:" << static_cast<int>(device.filteredRSSI)
                  << " dBm | ";
        if (device.hasDistanceEstimate) {
            std::cout << "D:" << device.distanceMeters << "m\n";
        } else {
            std::cout << "D:--\n";
        }
        std::cout << "CH " << device.channel << "\n";
        std::cout << "AGE " << (simulation.now - device.lastSeen) / 1000
                  << "s | SEEN " << device.seenCount << "\n";
        std::cout << "TREND: " << trendLabel(device.rssiTrend) << "\n";
        std::cout << "RISK: " << riskLabel(risk.level) << " "
                  << static_cast<unsigned>(risk.score) << "/100\n";
    } else {
        const size_t count = navigator.matchedCount(devices);
        const size_t selected = selectedFilteredIndex(simulation);
        std::cout << navigator.filterName() << " (" << count << ")\n"
                  << "--------------------------------\n";
        if (count == 0) {
            std::cout << (devices.deviceCount() == 0
                              ? "Scanning...\n"
                              : "No matching devices\n");
        } else {
            size_t filteredIndex = 0;
            size_t renderedRows = 0;
            size_t start = selected >= 3 ? selected - 2 : 0;
            for (size_t i = 0; i < devices.deviceCount() &&
                               renderedRows < 3; ++i) {
                const Device* device = devices.deviceAt(i);
                const bool matches =
                    navigator.filter() == DEVICE_FILTER_ALL ||
                    (navigator.filter() == DEVICE_FILTER_UNKNOWN &&
                     !device->known) ||
                    (navigator.filter() == DEVICE_FILTER_KNOWN &&
                     device->known);
                if (!matches) {
                    continue;
                }
                if (filteredIndex++ < start) {
                    continue;
                }
                std::cout << (filteredIndex - 1 == selected ? ">" : " ")
                          << (device->known ? "KNOWN " : "UNKNOWN ");
                if (device->hasSSID) {
                    std::cout << std::string(device->ssid).substr(0, 8);
                } else {
                    char mac[18];
                    formatMac(device->mac, mac, sizeof(mac));
                    std::cout << std::string(mac).substr(9);
                }
                std::cout << "\n  RSSI " << device->rawRSSI << " dBm\n";
                ++renderedRows;
            }
        }
    }

    std::cout << "----------------------------------------\n"
              << "Simulated alert LED: "
              << (simulation.alertLed.on() ? "ON" : "OFF") << "\n"
              << "Time: " << simulation.now / 1000 << "s\n"
              << "+---------------------------------------+\n";
}

void updateAlert(Simulation& simulation) {
    bool highRiskFound = false;
    for (size_t i = 0; i < simulation.devices.deviceCount(); ++i) {
        if (simulation.riskEngine
                .evaluate(*simulation.devices.deviceAt(i), simulation.now)
                .level == RISK_HIGH) {
            highRiskFound = true;
            break;
        }
    }
    simulation.alertActive =
        simulation.alertController.update(highRiskFound, simulation.now);
    simulation.alertLed.update(simulation.alertActive, true,
                               static_cast<uint32_t>(simulation.now));
}

void addObservation(Simulation& simulation, uint8_t suffix, const char* ssid,
                    int rssi, RadioFrameType frameType, uint8_t subtype) {
    RadioObservation observation{};
    observation.mac[0] = 0x02;
    observation.mac[5] = suffix;
    observation.rssi = rssi;
    observation.channel = suffix == 2 ? 11 : 6;
    observation.timestamp = simulation.now;
    observation.hasSSID = true;
    std::strncpy(observation.ssid, ssid, sizeof(observation.ssid) - 1);
    observation.frameType = frameType;
    observation.frameSubtype = subtype;
    simulation.devices.update(observation);
}

void simulateFeatures(Simulation& simulation) {
    simulation.now += 1000;
    const int seconds = static_cast<int>(simulation.now / 1000);
    const int approachingRssi = std::min(-50, -76 + seconds * 2);
    const int movingAwayRssi = std::max(-78, -52 - seconds / 4);

    addObservation(simulation, 1, "Demo-AP", approachingRssi,
                   FRAME_MANAGEMENT, 8);
    addObservation(simulation, 2, "Demo-Client", -68,
                   FRAME_MANAGEMENT, 4);
    addObservation(simulation, 3, "Known-Sensor", movingAwayRssi,
                   FRAME_DATA, 0);
    simulation.devices.expire(simulation.now);
    simulation.navigator.sync(simulation.devices);
    updateAlert(simulation);
}

bool handleCommand(Simulation& simulation, const std::string& command) {
    if (command == "q" || command == "quit") {
        return false;
    }
    if (command == "n" || command == "3") {
        simulation.navigator.next(simulation.devices);
    } else if (command == "p" || command == "4") {
        simulation.navigator.previous(simulation.devices);
    } else if (command == "m" || command == "2") {
        simulation.navigator.inspect();
    } else if (command == "l" || command == "b") {
        if (simulation.navigator.detailMode()) {
            simulation.navigator.inspect();
        }
    } else if (command == "k" || command == "5") {
        const Device* selected =
            simulation.navigator.selected(simulation.devices);
        if (selected != nullptr) {
            const bool newKnown = !selected->known;
            simulation.navigator.mark(simulation.devices, newKnown, true,
                                      false);
        }
    } else if (command == "f") {
        simulation.navigator.cycleFilter(simulation.devices);
    } else if (command == "s") {
        simulateFeatures(simulation);
    } else if (command == "a") {
        while (simulation.now <
               SentinelConfig::kInitialDiscoveryPeriodMs) {
            simulateFeatures(simulation);
        }
    } else if (command == "h" || command == "help") {
        std::cout << "Commands: s=simulate 1s, a=finish initial scan, "
                     "n/p=next/previous, m/l=details/list, "
                     "k=mark known, f=cycle filter, q=quit\n";
    } else {
        std::cout << "Unknown command. Enter h for help.\n";
    }
    return true;
}

}  // namespace

int main() {
    Simulation simulation;
    const uint8_t knownMac[6] = {0x02, 0, 0, 0, 0, 3};
    simulation.devices.setKnown(knownMac, true);
    simulateFeatures(simulation);
    simulation.navigator.sync(simulation.devices);

    std::cout << "Host-only IoT Sentinel simulation; all sample devices are "
                 "fictional.\n"
                 "Enter h for commands. No ESP32 or OLED is required.\n";
    renderOledMock(simulation);

    std::string command;
    while (std::cout << "> " && std::getline(std::cin, command)) {
        if (!handleCommand(simulation, command)) {
            break;
        }
        renderOledMock(simulation);
    }
    return 0;
}
