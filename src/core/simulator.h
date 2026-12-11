#pragma once

#include "core/firmware.h"
#include <array>

namespace ssd {
enum class Fault { None, Read, Download, Corrupt, Commit };

class SimulatedDrive final : public Drive {
public:
    Bytes readSmart() override;
    Bytes identify() override;
    void inject(Fault fault) { fault_ = fault; }
    int activeSlot() const { return active_; }

private:
    friend UpdateResult update(SimulatedDrive&, const Bytes&, const std::string&);
    bool consume(Fault fault);
    void download(const Bytes& image);
    void commit(int target, const std::string& digest);
    void rollback(int previous) noexcept;

    Fault fault_ = Fault::None;
    int active_ = 1;
    unsigned sample_ = 0;
    std::array<std::string, 2> revisions_{"1.04", "1.03"};
    Bytes staging_;
};
}
