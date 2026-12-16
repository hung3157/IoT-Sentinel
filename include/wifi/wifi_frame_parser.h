#pragma once

#include <cstddef>
#include <cstdint>

bool extractManagementSsid(const uint8_t* frame, size_t payloadLength,
                           char* ssid, size_t ssidCapacity);

bool extractFrameTransmitterMac(const uint8_t* frame, size_t payloadLength,
                                uint8_t mac[6]);
bool extractFrameDeviceMac(const uint8_t* frame, size_t payloadLength,
                           uint8_t mac[6]);
