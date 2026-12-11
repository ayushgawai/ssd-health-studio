#include "core/nvme.h"
#include <stdexcept>
namespace ssd {
std::unique_ptr<Drive> openNative(const std::string&) {
    throw std::runtime_error("Native NVMe reads require Linux or Windows");
}
}
