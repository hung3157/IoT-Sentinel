#pragma once

#include <cstddef>
#include <cstdint>

bool extractManagementSsid(const uint8_t* frame, size_t payloadLength,
                           char* ssid, size_t ssidCapacity);
