#include "core/nvme.h"

#include <linux/nvme_ioctl.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <stdexcept>
#include <system_error>

namespace ssd {
namespace {
class LinuxDrive final : public Drive {
public:
    explicit LinuxDrive(const std::string& path) : fd_(::open(path.c_str(), O_RDONLY | O_CLOEXEC)) {
        if (fd_ < 0) throw std::system_error(errno, std::generic_category(), "Open " + path);
    }
    ~LinuxDrive() override { ::close(fd_); }
    Bytes readSmart() override {
        // NUMD is the zero-based number of DWORDs. Use the all-namespaces NSID.
        return admin(0x02, 0xffffffffu, ((smartSize / 4 - 1) << 16) | 0x02, smartSize);
    }
    Bytes identify() override { return admin(0x06, 0, 1, identifySize); }

private:
    Bytes admin(std::uint8_t opcode, std::uint32_t nsid, std::uint32_t cdw10, std::uint32_t size) {
        Bytes data(size);
        nvme_admin_cmd cmd{};
        cmd.opcode = opcode;
        cmd.nsid = nsid;
        cmd.cdw10 = cdw10;
        cmd.addr = reinterpret_cast<std::uintptr_t>(data.data());
        cmd.data_len = size;
        cmd.timeout_ms = 5000;
        int status = ::ioctl(fd_, NVME_IOCTL_ADMIN_CMD, &cmd);
        if (status < 0) throw std::system_error(errno, std::generic_category(), "NVME_IOCTL_ADMIN_CMD");
        if (status != 0) throw std::runtime_error("NVMe completion status " + std::to_string(status));
        return data;
    }
    int fd_;
};
}
std::unique_ptr<Drive> openNative(const std::string& path) {
    return std::make_unique<LinuxDrive>(path);
}
}
