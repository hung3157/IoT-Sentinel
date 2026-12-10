#include "tracking/device_navigator.h"

#include <cstring>

DeviceNavigator::DeviceNavigator()
    : hasSelection_(false), detailMode_(false),
      filter_(DEVICE_FILTER_ALL) {
    std::memset(selectedMac_, 0, sizeof(selectedMac_));
}

void DeviceNavigator::reset() {
    hasSelection_ = false;
    detailMode_ = false;
    filter_ = DEVICE_FILTER_ALL;
    std::memset(selectedMac_, 0, sizeof(selectedMac_));
}

bool DeviceNavigator::matches(const Device& device) const {
    if (filter_ == DEVICE_FILTER_UNKNOWN) {
        return !device.known;
    }
    if (filter_ == DEVICE_FILTER_KNOWN) {
        return device.known;
    }
    return true;
}

size_t DeviceNavigator::findSelectionInFilter(
    const DeviceManager& devices) const {
    if (!hasSelection_) {
        return devices.deviceCount();
    }
    size_t filteredIndex = 0;
    for (size_t i = 0; i < devices.deviceCount(); ++i) {
        const Device* device = devices.deviceAt(i);
        if (matches(*device)) {
            if (std::memcmp(device->mac, selectedMac_,
                            sizeof(selectedMac_)) == 0) {
                return filteredIndex;
            }
            ++filteredIndex;
        }
    }
    return devices.deviceCount();
}

NavigationResult DeviceNavigator::sync(const DeviceManager& devices) {
    if (matchedCount(devices) == 0) {
        hasSelection_ = false;
        detailMode_ = false;
        std::memset(selectedMac_, 0, sizeof(selectedMac_));
        return NAVIGATION_EMPTY;
    }

    const size_t selectedIndex = findSelectionInFilter(devices);
    if (selectedIndex < devices.deviceCount()) {
        size_t filteredIndex = 0;
        for (size_t i = 0; i < devices.deviceCount(); ++i) {
            const Device* device = devices.deviceAt(i);
            if (matches(*device)) {
                if (filteredIndex == selectedIndex) {
                    std::memcpy(selectedMac_, device->mac,
                                sizeof(selectedMac_));
                    hasSelection_ = true;
                    return NAVIGATION_CHANGED;
                }
                ++filteredIndex;
            }
        }
    }

    for (size_t i = 0; i < devices.deviceCount(); ++i) {
        const Device* device = devices.deviceAt(i);
        if (matches(*device)) {
            std::memcpy(selectedMac_, device->mac, sizeof(selectedMac_));
            hasSelection_ = true;
            return NAVIGATION_SELECTED_EXPIRED;
        }
    }
    return NAVIGATION_EMPTY;
}

NavigationResult DeviceNavigator::next(const DeviceManager& devices) {
    const size_t count = matchedCount(devices);
    if (count == 0) {
        return NAVIGATION_EMPTY;
    }
    const size_t selectedIndex = findSelectionInFilter(devices);
    size_t nextIndex = 0;
    if (selectedIndex < count) {
        nextIndex = (selectedIndex + 1) % count;
    }
    size_t filteredIndex = 0;
    for (size_t i = 0; i < devices.deviceCount(); ++i) {
        const Device* device = devices.deviceAt(i);
        if (matches(*device)) {
            if (filteredIndex == nextIndex) {
                std::memcpy(selectedMac_, device->mac,
                            sizeof(selectedMac_));
                hasSelection_ = true;
                return NAVIGATION_CHANGED;
            }
            ++filteredIndex;
        }
    }
    return NAVIGATION_EMPTY;
}

NavigationResult DeviceNavigator::previous(const DeviceManager& devices) {
    const size_t count = matchedCount(devices);
    if (count == 0) {
        return NAVIGATION_EMPTY;
    }
    const size_t selectedIndex = findSelectionInFilter(devices);
    size_t previousIndex = count - 1;
    if (selectedIndex < count) {
        previousIndex =
            selectedIndex == 0 ? count - 1 : selectedIndex - 1;
    }
    size_t filteredIndex = 0;
    for (size_t i = 0; i < devices.deviceCount(); ++i) {
        const Device* device = devices.deviceAt(i);
        if (matches(*device)) {
            if (filteredIndex == previousIndex) {
                std::memcpy(selectedMac_, device->mac,
                            sizeof(selectedMac_));
                hasSelection_ = true;
                return NAVIGATION_CHANGED;
            }
            ++filteredIndex;
        }
    }
    return NAVIGATION_EMPTY;
}

NavigationResult DeviceNavigator::inspect() {
    if (!hasSelection_) {
        return NAVIGATION_EMPTY;
    }
    detailMode_ = !detailMode_;
    return NAVIGATION_CHANGED;
}

NavigationResult DeviceNavigator::cycleFilter(
    const DeviceManager& devices) {
    if (filter_ == DEVICE_FILTER_ALL) {
        return setFilter(DEVICE_FILTER_UNKNOWN, devices);
    }
    if (filter_ == DEVICE_FILTER_UNKNOWN) {
        return setFilter(DEVICE_FILTER_KNOWN, devices);
    }
    return setFilter(DEVICE_FILTER_ALL, devices);
}

NavigationResult DeviceNavigator::setFilter(
    DeviceFilter filter, const DeviceManager& devices) {
    filter_ = filter;
    detailMode_ = false;
    return sync(devices);
}

NavigationResult DeviceNavigator::chooseFallback(
    const DeviceManager& devices, size_t previousFilteredIndex) {
    const size_t count = matchedCount(devices);
    if (count == 0) {
        hasSelection_ = false;
        detailMode_ = false;
        std::memset(selectedMac_, 0, sizeof(selectedMac_));
        return NAVIGATION_EMPTY;
    }

    size_t targetIndex = previousFilteredIndex;
    if (targetIndex >= count) {
        targetIndex = count - 1;
    }
    size_t filteredIndex = 0;
    for (size_t i = 0; i < devices.deviceCount(); ++i) {
        const Device* device = devices.deviceAt(i);
        if (matches(*device)) {
            if (filteredIndex == targetIndex) {
                std::memcpy(selectedMac_, device->mac,
                            sizeof(selectedMac_));
                hasSelection_ = true;
                detailMode_ = false;
                return NAVIGATION_CHANGED;
            }
            ++filteredIndex;
        }
    }
    return NAVIGATION_EMPTY;
}

NavigationResult DeviceNavigator::mark(DeviceManager& devices,
                                       bool newKnownState,
                                       bool saveSucceeded,
                                       bool wasSelectedExpired) {
    if (wasSelectedExpired || !hasSelection_) {
        sync(devices);
        return NAVIGATION_SELECTED_EXPIRED;
    }
    if (!saveSucceeded) {
        return NAVIGATION_NO_CHANGE;
    }

    size_t previousFilteredIndex = findSelectionInFilter(devices);
    if (previousFilteredIndex >= devices.deviceCount()) {
        return sync(devices);
    }
    uint8_t markedMac[6];
    std::memcpy(markedMac, selectedMac_, sizeof(markedMac));
    if (!devices.setKnown(markedMac, newKnownState)) {
        return NAVIGATION_NO_CHANGE;
    }
    return chooseFallback(devices, previousFilteredIndex);
}

DeviceFilter DeviceNavigator::filter() const {
    return filter_;
}

bool DeviceNavigator::detailMode() const {
    return detailMode_;
}

size_t DeviceNavigator::matchedCount(
    const DeviceManager& devices) const {
    size_t count = 0;
    for (size_t i = 0; i < devices.deviceCount(); ++i) {
        if (matches(*devices.deviceAt(i))) {
            ++count;
        }
    }
    return count;
}

const Device* DeviceNavigator::selected(
    const DeviceManager& devices) const {
    if (!hasSelection_) {
        return nullptr;
    }
    return devices.findByMac(selectedMac_);
}

const char* DeviceNavigator::filterName() const {
    if (filter_ == DEVICE_FILTER_UNKNOWN) {
        return "UNKNOWN";
    }
    if (filter_ == DEVICE_FILTER_KNOWN) {
        return "KNOWN";
    }
    return "ALL";
}

bool DeviceNavigator::hasSelection() const {
    return hasSelection_;
}

bool DeviceNavigator::hasMac(const uint8_t mac[6]) const {
    return hasSelection_ &&
           std::memcmp(selectedMac_, mac, sizeof(selectedMac_)) == 0;
}

void DeviceNavigator::getSelectedMac(uint8_t mac[6]) const {
    if (hasSelection_) {
        std::memcpy(mac, selectedMac_, sizeof(selectedMac_));
    } else {
        std::memset(mac, 0, sizeof(selectedMac_));
    }
}
