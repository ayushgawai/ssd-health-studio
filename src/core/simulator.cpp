#include "core/simulator.h"
#include <algorithm>
#include <stdexcept>

namespace ssd {
namespace {
void putField(Bytes& page, unsigned offset, unsigned width, const std::string& value) {
    std::fill_n(page.begin() + offset, width, ' ');
    std::copy_n(value.begin(), std::min<std::size_t>(width, value.size()), page.begin() + offset);
}

void putCounter(Bytes& page, unsigned offset, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) {
        page[offset + i] = static_cast<std::uint8_t>(value);
        value >>= 8;
    }
}
}

bool SimulatedDrive::consume(Fault fault) {
    if (fault_ != fault) return false;
    fault_ = Fault::None;
    return true;
}

Bytes SimulatedDrive::readSmart() {
    if (consume(Fault::Read)) throw std::runtime_error("Injected SMART read failure");
    Bytes page(smartSize);
    const unsigned kelvin = 307 + sample_++ % 4;
    page[1] = static_cast<std::uint8_t>(kelvin);
    page[2] = static_cast<std::uint8_t>(kelvin >> 8);
    page[3] = 99;
    page[4] = 10;
    page[5] = 7;
    putCounter(page, 32, 15420000);
    putCounter(page, 48, 9831000);
    putCounter(page, 112, 384);
    putCounter(page, 128, 12480);
    putCounter(page, 144, 2);
    putCounter(page, 160, 1);
    putCounter(page, 176, 1);
    return page;
}

Bytes SimulatedDrive::identify() {
    Bytes page(identifySize);
    putField(page, 4, 20, "SIM00000001");
    putField(page, 24, 40, "Studio NVMe 1 TB");
    putField(page, 64, 8, revisions_[active_ - 1]);
    page[260] = 0x04; // FRMW: two writable slots
    page[516] = 1;    // NN: one namespace
    return page;
}

void SimulatedDrive::download(const Bytes& image) {
    staging_ = image;
    if (consume(Fault::Download)) throw std::runtime_error("Injected download failure");
    if (consume(Fault::Corrupt)) staging_.front() ^= 1;
}

void SimulatedDrive::commit(int target, const std::string& digest) {
    revisions_[target - 1] = digest.substr(0, 8);
    active_ = target;
    if (consume(Fault::Commit)) throw std::runtime_error("Injected failure after slot activation");
    staging_.clear();
}

void SimulatedDrive::rollback(int previous) noexcept {
    active_ = previous;
    staging_.clear();
}
}
