#include "wifi/wifi_frame_parser.h"

#include <cstring>

namespace {

constexpr size_t kManagementHeaderLength = 24;
constexpr size_t kBeaconFixedFieldsLength = 12;
constexpr size_t kSsidMaxLength = 32;

}

bool extractManagementSsid(const uint8_t* frame, size_t payloadLength,
                           char* ssid, size_t ssidCapacity) {
    if (ssid == nullptr || ssidCapacity < kSsidMaxLength + 1) {
        return false;
    }
    ssid[0] = '\0';
    if (frame == nullptr || payloadLength < kManagementHeaderLength) {
        return false;
    }

    const uint16_t frameControl =
        static_cast<uint16_t>(frame[0]) |
        (static_cast<uint16_t>(frame[1]) << 8);
    const uint8_t frameType = (frameControl >> 2) & 0x03;
    const uint8_t subtype = (frameControl >> 4) & 0x0F;
    if (frameType != 0 || (subtype != 4 && subtype != 5 && subtype != 8)) {
        return false;
    }

    size_t offset = kManagementHeaderLength;
    if (subtype == 5 || subtype == 8) {
        if (payloadLength - offset < kBeaconFixedFieldsLength) {
            return false;
        }
        offset += kBeaconFixedFieldsLength;
    }

    while (offset < payloadLength) {
        if (payloadLength - offset < 2) {
            return false;
        }
        const uint8_t elementId = frame[offset];
        const size_t elementLength = frame[offset + 1];
        offset += 2;
        if (elementLength > payloadLength - offset) {
            return false;
        }

        if (elementId == 0) {
            if (elementLength == 0 || elementLength > kSsidMaxLength) {
                return false;
            }
            std::memcpy(ssid, frame + offset, elementLength);
            ssid[elementLength] = '\0';
            return true;
        }
        offset += elementLength;
    }

    return false;
}
