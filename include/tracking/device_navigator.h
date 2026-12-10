#pragma once

#include <cstddef>
#include <cstdint>

#include "tracking/device_manager.h"

enum DeviceFilter {
    DEVICE_FILTER_ALL,
    DEVICE_FILTER_UNKNOWN,
    DEVICE_FILTER_KNOWN
};

enum NavigationResult {
    NAVIGATION_NO_CHANGE,
    NAVIGATION_CHANGED,
    NAVIGATION_EMPTY,
    NAVIGATION_SELECTED_EXPIRED
};

class DeviceNavigator {
public:
    DeviceNavigator();

    void reset();
    NavigationResult sync(const DeviceManager& devices);
    NavigationResult next(const DeviceManager& devices);
    NavigationResult previous(const DeviceManager& devices);
    NavigationResult inspect();
    NavigationResult cycleFilter(const DeviceManager& devices);
    NavigationResult setFilter(DeviceFilter filter,
                               const DeviceManager& devices);

    NavigationResult mark(DeviceManager& devices,
                          bool newKnownState,
                          bool saveSucceeded,
                          bool wasSelectedExpired);

    DeviceFilter filter() const;
    bool detailMode() const;
    size_t matchedCount(const DeviceManager& devices) const;
    const Device* selected(const DeviceManager& devices) const;
    const char* filterName() const;
    bool hasSelection() const;
    bool hasMac(const uint8_t mac[6]) const;
    void getSelectedMac(uint8_t mac[6]) const;

private:
    bool matches(const Device& device) const;
    size_t findSelectionInFilter(const DeviceManager& devices) const;
    NavigationResult chooseFallback(const DeviceManager& devices,
                                    size_t previousFilteredIndex);

    uint8_t selectedMac_[6];
    bool hasSelection_;
    bool detailMode_;
    DeviceFilter filter_;
};
