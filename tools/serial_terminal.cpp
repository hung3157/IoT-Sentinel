#include <cerrno>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <fcntl.h>
#include <cmath>
#include <iomanip>
#include <sys/ioctl.h>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#include <vector>

struct DeviceData {
    std::string mac;
    std::string name;
    std::string trend;
    std::string risk;
    bool known;
    int rawRssi;
    float averageRssi;
    int channel;
    unsigned long packets;
    unsigned long seen;
    unsigned long age;
    float distance;
    unsigned int activity;
    unsigned int riskScore;
    unsigned int frameType;
    unsigned int frameSubtype;
    unsigned long beaconCount;
    unsigned long probeRequestCount;
    unsigned long probeResponseCount;
};

struct ScreenData {
    unsigned long timeMs;
    size_t selected;
    bool detailMode;
    bool initialScan;
    std::vector<DeviceData> devices;
    std::string filterName;
    size_t filterCount;
    std::string selectedMac;
};

static bool helpMode = false;

static std::vector<std::string> splitLine(const std::string& line) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (true) {
        const size_t separator = line.find('|', start);
        if (separator == std::string::npos) {
            parts.push_back(line.substr(start));
            break;
        }
        parts.push_back(line.substr(start, separator - start));
        start = separator + 1;
    }
    return parts;
}

static bool readDevice(const std::vector<std::string>& fields,
                       DeviceData& device) {
    if (fields.size() != 21 || fields[0] != "@DEVICE") {
        return false;
    }

    device.known = std::atoi(fields[2].c_str()) != 0;
    device.mac = fields[3];
    device.name = fields[4];
    device.rawRssi = std::atoi(fields[5].c_str());
    device.averageRssi = (float)std::atof(fields[6].c_str());
    device.channel = std::atoi(fields[7].c_str());
    device.packets = std::strtoul(fields[8].c_str(), NULL, 10);
    device.seen = std::strtoul(fields[9].c_str(), NULL, 10);
    device.age = std::strtoul(fields[10].c_str(), NULL, 10);
    device.distance = (float)std::atof(fields[11].c_str());
    device.trend = fields[12];
    device.activity = (unsigned int)std::strtoul(fields[13].c_str(), NULL, 10);
    device.risk = fields[14];
    device.riskScore = (unsigned int)std::strtoul(fields[15].c_str(), NULL, 10);
    device.frameType = (unsigned int)std::strtoul(fields[16].c_str(), NULL, 10);
    device.frameSubtype =
        (unsigned int)std::strtoul(fields[17].c_str(), NULL, 10);
    device.beaconCount = std::strtoul(fields[18].c_str(), NULL, 10);
    device.probeRequestCount = std::strtoul(fields[19].c_str(), NULL, 10);
    device.probeResponseCount = std::strtoul(fields[20].c_str(), NULL, 10);
    return true;
}

static void printList(const ScreenData& screen) {
    std::cout << screen.filterName << " (" << screen.filterCount << ")\n";
    std::cout << "--------------------------------\n";
    if (screen.filterCount == 0) {
        if (screen.devices.empty() && screen.filterName == "ALL") {
            std::cout << "\nScanning...\n";
        } else if (screen.filterName == "UNKNOWN") {
            std::cout << "\nNo unknown devices\n";
        } else if (screen.filterName == "KNOWN") {
            std::cout << "\nNo known devices\n";
        } else {
            std::cout << "\nNo devices\n";
        }
        return;
    }

    size_t start = 0;
    if (screen.selected >= 3) {
        start = screen.selected - 2;
    }

    for (size_t row = 0;
         row < 3 && start + row < screen.devices.size();
         row++) {
        const DeviceData& device = screen.devices[start + row];
        std::string name = device.name;
        if (name == device.mac && name.length() > 9) {
            name = name.substr(9);
        }
        if (name.length() > 8) {
            name.resize(8);
        }
        std::cout << (start + row == screen.selected ? ">" : " ")
                  << (device.known ? "KNOWN " : "UNKNOWN ")
                  << name << "\n";
        std::cout << "  RSSI " << device.rawRssi << " dBm\n";
    }
}

static void printDetails(const ScreenData& screen) {
    if (screen.devices.empty() || screen.selected >= screen.devices.size()) {
        printList(screen);
        return;
    }

    const DeviceData& device = screen.devices[screen.selected];
    const char* role =
        (device.beaconCount > 0 || device.probeResponseCount > 0)
            ? "AP?"
            : (device.probeRequestCount > 0 ? "CLIENT?" : "UNKNOWN");

    std::cout << (device.known ? "KNOWN " : "UNKNOWN ")
              << "ROLE " << role << "\n";
    std::cout << "SSID: "
              << (device.name == device.mac ? "--" : device.name.substr(
                      0, std::min<size_t>(device.name.length(), 15)))
              << "\n";
    std::cout << "MAC " << device.mac << "\n";
    std::cout << "R:" << (int)std::round(device.averageRssi) << " dBm | ";
    if (device.distance >= 0.0f) {
        std::cout << "D:" << std::fixed << std::setprecision(1)
                  << device.distance << "m";
    } else {
        std::cout << "D:--";
    }
    std::cout << "\n";
    std::cout << "CH " << device.channel << "\n";
    std::cout << "AGE " << device.age << "s | SEEN "
              << (device.seen < 1000 ? std::to_string(device.seen)
                                     : std::to_string(device.seen / 1000) + "k")
              << "\n";
    std::cout << "TREND: " << device.trend << "\n";
    std::cout << "RISK: " << device.risk << " " << device.riskScore
              << "/100\n";
}

static void printHelpScreen() {
    std::cout << "\033[2J\033[H";
    std::cout << "ESP32 terminal test program\n"
              << "This program displays live data received from the board.\n"
              << "Device guesses use Wi-Fi frame clues or network-name keywords;\n"
              << "roles use accumulated frame counts; names are weak clues.\n"
              << "Manufacturer hints use a local Nmap OUI database only.\n"
              << "Guesses are not guaranteed to identify the real device.\n"
              << "Type a key and press Enter:\n"
              << "  1  Request a fresh screen report\n"
              << "  2  Switch between list and details\n"
              << "  3  Select the next detected device\n"
              << "  4  Select the previous detected device\n"
              << "  b  Return to the device list\n"
              << "  5  Mark the selected device known or unknown\n"
              << "  f  Cycle ALL -> UNKNOWN -> KNOWN -> ALL\n"
              << "  h  Show this help\n"
              << "  q  Quit\n\n"
              << "Press b to return to the device list.\n"
              << std::flush;
}

static void printScreen(const ScreenData& screen) {
    std::cout << "\033[2J\033[H";
    if (helpMode) {
        printHelpScreen();
        return;
    }

    if (screen.initialScan) {
        std::cout << "INITIAL WIFI SCAN\n";
        std::cout << "--------------------------------\n";
        std::cout << "\nCollecting devices...\n";
        std::cout << "\nFound: " << screen.devices.size() << "\n";
        std::cout << "\nPlease wait\n";
    } else if (screen.detailMode) {
        printDetails(screen);
    } else {
        printList(screen);
    }
    std::cout << std::flush;
}

static bool sendCommand(int serialFd, char command) {
    const char message[] = {command, '\n'};
    const ssize_t sent = write(serialFd, message, sizeof(message));
    if (sent != (ssize_t)sizeof(message)) {
        std::cerr << "Could not send command to ESP32: "
                  << std::strerror(errno) << "\n";
        return false;
    }
    return true;
}

static bool processLine(const std::string& line, ScreenData& screen) {
    const std::vector<std::string> fields = splitLine(line);
    if (fields.empty()) {
        return false;
    }

    if (fields[0] == "@SCREEN" && fields.size() == 6) {
        screen.timeMs = std::strtoul(fields[1].c_str(), NULL, 10);
        screen.selected = (size_t)std::strtoul(fields[3].c_str(), NULL, 10);
        screen.detailMode = std::atoi(fields[4].c_str()) != 0;
        screen.initialScan = std::atoi(fields[5].c_str()) != 0;
        screen.devices.clear();
    } else if (fields[0] == "@FILTER" && fields.size() == 4) {
        screen.filterName = fields[1];
        screen.filterCount = std::strtoul(fields[2].c_str(), NULL, 10);
        screen.selectedMac = fields[3];
    } else if (fields[0] == "@DEVICE") {
        DeviceData device{};
        if (readDevice(fields, device)) {
            screen.devices.push_back(device);
        } else {
            std::cerr << "Ignoring malformed ESP32 device record ("
                      << fields.size() << " fields).\n";
        }
    } else if (fields[0] == "@END") {
        if (screen.filterName == "UNKNOWN" ||
            screen.filterName == "KNOWN") {
            std::vector<DeviceData> filtered;
            for (size_t i = 0; i < screen.devices.size(); ++i) {
                if ((screen.filterName == "UNKNOWN" &&
                     !screen.devices[i].known) ||
                    (screen.filterName == "KNOWN" &&
                     screen.devices[i].known)) {
                    filtered.push_back(screen.devices[i]);
                }
            }
            screen.devices.swap(filtered);
        }
        screen.selected = 0;
        for (size_t i = 0; i < screen.devices.size(); ++i) {
            if (screen.devices[i].mac == screen.selectedMac) {
                screen.selected = i;
                break;
            }
        }
        printScreen(screen);
        return true;
    }
    return false;
}

static bool configureSerial(int serialFd) {
    struct termios options;
    if (tcgetattr(serialFd, &options) != 0) {
        return false;
    }

    options.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR |
                         IGNCR | ICRNL | IXON);
    options.c_oflag &= ~OPOST;
    options.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    options.c_cflag &= ~(CSIZE | PARENB | HUPCL);
    options.c_cflag |= CS8 | CLOCAL | CREAD;
    options.c_cc[VMIN] = 0;
    options.c_cc[VTIME] = 0;
    if (cfsetispeed(&options, B115200) != 0 ||
        cfsetospeed(&options, B115200) != 0 ||
        tcsetattr(serialFd, TCSANOW, &options) != 0) {
        return false;
    }
#if defined(TIOCM_DTR) && defined(TIOCM_RTS)
    int modemStatus = 0;
    if (ioctl(serialFd, TIOCMGET, &modemStatus) == 0) {
        modemStatus &= ~(TIOCM_DTR | TIOCM_RTS);
        ioctl(serialFd, TIOCMSET, &modemStatus);
    }
#endif
    tcflush(serialFd, TCIFLUSH);
    return true;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: make simulator PORT=/dev/ttyUSB0\n"
                  << "Find the port with: make ports\n";
        return 1;
    }

    const int serialFd = open(argv[1], O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (serialFd < 0) {
        std::cerr << "Could not open " << argv[1] << ": "
                  << std::strerror(errno) << "\n";
        return 1;
    }
    if (!configureSerial(serialFd)) {
        std::cerr << "Could not configure " << argv[1] << ": "
                  << std::strerror(errno) << "\n";
        close(serialFd);
        return 1;
    }

    ScreenData screen{};
    screen.filterName = "ALL";
    screen.filterCount = 0;
    std::string inputLine;
    std::string serialLine;
    while (true) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(STDIN_FILENO, &readSet);
        FD_SET(serialFd, &readSet);
        const int maxFd = serialFd > STDIN_FILENO ? serialFd : STDIN_FILENO;

        struct timeval timeout = {1, 0};
        const int ready = select(maxFd + 1, &readSet, NULL, NULL, &timeout);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::cerr << "Serial wait failed: " << std::strerror(errno) << "\n";
            break;
        }

        if (FD_ISSET(serialFd, &readSet)) {
            char buffer[256];
            const ssize_t bytesRead = read(serialFd, buffer, sizeof(buffer));
            if (bytesRead > 0) {
                for (ssize_t i = 0; i < bytesRead; i++) {
                    if (buffer[i] == '\n') {
                        processLine(serialLine, screen);
                        serialLine.clear();
                    } else if (buffer[i] != '\r' && serialLine.length() < 512) {
                        serialLine += buffer[i];
                    }
                }
            } else if (bytesRead < 0 && errno != EAGAIN && errno != EINTR) {
                std::cerr << "Could not read from ESP32: "
                          << std::strerror(errno) << "\n";
                break;
            }
        }

        if (FD_ISSET(STDIN_FILENO, &readSet)) {
            char input[64];
            const ssize_t bytesRead = read(STDIN_FILENO, input, sizeof(input));
            if (bytesRead <= 0) {
                break;
            }
            for (ssize_t i = 0; i < bytesRead; i++) {
                if (input[i] == '\n' || input[i] == '\r') {
                    if (inputLine.empty()) {
                        continue;
                    }
                    const char command = inputLine[0];
                    inputLine.clear();
                    if (command == 'q' || command == 'Q') {
                        close(serialFd);
                        std::cout << "\nDisconnected from ESP32.\n";
                        return 0;
                    } else if (command == 'h' || command == 'H') {
                        helpMode = true;
                        printHelpScreen();
                    } else if (command == 'b' || command == 'B') {
                        if (sendCommand(serialFd, 'L')) {
                            helpMode = false;
                            screen.detailMode = false;
                            printScreen(screen);
                        }
                    } else if (command == '4') {
                        helpMode = false;
                        sendCommand(serialFd, 'P');
                    } else if (command == '1') {
                        sendCommand(serialFd, 'R');
                    } else if (command == '2') {
                        sendCommand(serialFd, 'M');
                    } else if (command == '3') {
                        sendCommand(serialFd, 'N');
                    } else if (command == '5') {
                        sendCommand(serialFd, 'K');
                    } else if (command == 'f' || command == 'F') {
                        helpMode = false;
                        sendCommand(serialFd, 'F');
                    } else {
                        std::cout << "Unknown key. Press h for help.\n";
                    }
                } else if (inputLine.length() < 16) {
                    inputLine += input[i];
                }
            }
        }
    }

    close(serialFd);
    return 0;
}
