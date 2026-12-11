#include "core/nvme.h"

#include <algorithm>
#include <stdexcept>

namespace ssd {
namespace {
// Multiply a decimal accumulator by 256 for each incoming big-endian digit.
// This preserves all 128 bits on compilers without native 128-bit integers.
std::string counter(const Bytes& page, std::size_t offset) {
    std::string digits = "0";
    for (int i = 15; i >= 0; --i) {
        unsigned carry = page[offset + i];
        for (auto& digit : digits) {
            carry += 256u * static_cast<unsigned>(digit - '0');
            digit = static_cast<char>('0' + carry % 10);
            carry /= 10;
        }
        while (carry) {
            digits.push_back(static_cast<char>('0' + carry % 10));
            carry /= 10;
        }
    }
    std::reverse(digits.begin(), digits.end());
    return digits;
}

std::string field(const Bytes& page, std::size_t offset, std::size_t width) {
    std::string value;
    for (std::size_t i = offset; i < offset + width && page[i]; ++i) {
        value.push_back(page[i] >= 32 && page[i] < 127 ? static_cast<char>(page[i]) : '?');
    }
    const auto last = value.find_last_not_of(' ');
    if (last == std::string::npos) return {};
    return value.substr(value.find_first_not_of(' '), last - value.find_first_not_of(' ') + 1);
}
}

Health parseSmart(const Bytes& page) {
    if (page.size() < smartSize) throw std::runtime_error("Truncated SMART log");
    const unsigned kelvin = page[1] | (static_cast<unsigned>(page[2]) << 8);
    Health health{page[5], std::nullopt, page[3], counter(page, 160), counter(page, 128)};
    if (kelvin != 0) health.temperatureC = kelvin - 273.15;
    return health;
}

Controller parseIdentify(const Bytes& page) {
    if (page.size() < identifySize) throw std::runtime_error("Truncated Identify Controller data");
    return {field(page, 4, 20), field(page, 24, 40), field(page, 64, 8)};
}

Snapshot poll(Drive& drive) {
    return {parseIdentify(drive.identify()), parseSmart(drive.readSmart())};
}
}
