#pragma once

#include "core/nvme.h"
#include <filesystem>

namespace ssd {
class SimulatedDrive;
constexpr std::size_t maxImageBytes = 16 * 1024 * 1024;
enum class Stage { Verify, Download, Commit, Rollback, Failed, Complete };
const char* stageName(Stage stage);

struct UpdateResult {
    std::vector<Stage> stages;
    std::string error;
    bool succeeded() const { return !stages.empty() && stages.back() == Stage::Complete; }
};

Bytes readImage(const std::filesystem::path& path);
std::string sha256(const Bytes& image);
UpdateResult update(SimulatedDrive& drive, const Bytes& image, const std::string& expectedHash);
}
