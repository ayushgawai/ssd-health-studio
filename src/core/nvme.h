#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ssd {
using Bytes = std::vector<std::uint8_t>;
constexpr std::size_t smartSize = 512;
constexpr std::size_t identifySize = 4096;

struct Health {
    unsigned percentageUsed;
    std::optional<double> temperatureC;
    unsigned availableSpare;
    std::string mediaErrors;
    std::string powerOnHours;
};

struct Controller {
    std::string serial;
    std::string model;
    std::string revision;
};

struct Snapshot {
    Controller controller;
    Health health;
};

class Drive {
public:
    virtual ~Drive() = default;
    virtual Bytes readSmart() = 0;
    virtual Bytes identify() = 0;
};

Health parseSmart(const Bytes& page);
Controller parseIdentify(const Bytes& page);
Snapshot poll(Drive& drive);
std::unique_ptr<Drive> openNative(const std::string& device);
}
