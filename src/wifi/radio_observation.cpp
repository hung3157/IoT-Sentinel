#include "wifi/radio_observation.h"

#include <cstdio>

void formatMac(const uint8_t mac[6], char* output, size_t outputSize) {
    if (output == nullptr || outputSize == 0) {
        return;
    }
    if (mac == nullptr) {
        output[0] = '\0';
        return;
    }

    snprintf(output, outputSize, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
