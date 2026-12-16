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

bool extractFrameDeviceMac(const uint8_t* frame, size_t payloadLength,
                           uint8_t mac[6]) {
    return extractFrameTransmitterMac(frame, payloadLength, mac);
}

bool extractFrameTransmitterMac(const uint8_t* frame, size_t payloadLength,
                                uint8_t mac[6]) {
    if (frame == nullptr || mac == nullptr || payloadLength < 2) {
        return false;
    }

    const uint16_t frameControl =
        static_cast<uint16_t>(frame[0]) |
        (static_cast<uint16_t>(frame[1]) << 8);
    const uint8_t frameType = (frameControl >> 2) & 0x03;
    const uint8_t subtype = (frameControl >> 4) & 0x0F;
    const bool toDs = (frameControl & 0x0100) != 0;
    const bool fromDs = (frameControl & 0x0200) != 0;
    if ((frameControl & 0x0003) != 0) {
        return false;
    }

    size_t transmitterOffset = 10;
    if (frameType == 0) {
        if (payloadLength < kManagementHeaderLength) {
            return false;
        }
    } else if (frameType == 2) {
        if (payloadLength < 24) {
            return false;
        }
        if (toDs && fromDs) {
            if (payloadLength < 30) {
                return false;
            }
        }
    } else if (frameType == 1) {
        if (subtype != 8 && subtype != 9 && subtype != 10 &&
            subtype != 11 && subtype != 14 && subtype != 15) {
            return false;
        }
    } else {
        return false;
    }

    if (payloadLength < transmitterOffset + 6) {
        return false;
    }
    std::memcpy(mac, frame + transmitterOffset, 6);
    return true;
}
