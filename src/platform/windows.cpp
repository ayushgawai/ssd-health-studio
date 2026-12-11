#include "core/nvme.h"

#include <windows.h>
#include <winioctl.h>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <system_error>

namespace ssd {
namespace {
class WindowsDrive final : public Drive {
public:
    explicit WindowsDrive(const std::string& path)
        : handle_(CreateFileA(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)) {
        if (handle_ == INVALID_HANDLE_VALUE)
            throw std::system_error(GetLastError(), std::system_category(), "Open " + path);
    }
    ~WindowsDrive() override { CloseHandle(handle_); }
    Bytes readSmart() override {
        return query(StorageDeviceProtocolSpecificProperty, NVMeDataTypeLogPage, 0x02, smartSize);
    }
    Bytes identify() override {
        return query(StorageAdapterProtocolSpecificProperty, NVMeDataTypeIdentify, 1, identifySize);
    }

private:
    Bytes query(STORAGE_PROPERTY_ID property, DWORD type, DWORD value, DWORD length) {
        constexpr auto requestOffset = offsetof(STORAGE_PROPERTY_QUERY, AdditionalParameters);
        constexpr auto responseOffset = offsetof(STORAGE_PROTOCOL_DATA_DESCRIPTOR, ProtocolSpecificData);
        STORAGE_PROPERTY_QUERY header{};
        header.PropertyId = property;
        header.QueryType = PropertyStandardQuery;
        STORAGE_PROTOCOL_SPECIFIC_DATA protocol{};
        protocol.ProtocolType = ProtocolTypeNvme;
        protocol.DataType = type;
        protocol.ProtocolDataRequestValue = value;
        protocol.ProtocolDataOffset = sizeof(protocol);
        protocol.ProtocolDataLength = length;

        Bytes buffer(requestOffset + sizeof(protocol) + length);
        std::memcpy(buffer.data(), &header, requestOffset);
        std::memcpy(buffer.data() + requestOffset, &protocol, sizeof(protocol));
        const auto bufferSize = static_cast<DWORD>(buffer.size());
        DWORD received = 0;
        if (!DeviceIoControl(handle_, IOCTL_STORAGE_QUERY_PROPERTY, buffer.data(), bufferSize,
                             buffer.data(), bufferSize, &received, nullptr))
            throw std::system_error(GetLastError(), std::system_category(), "NVMe property query");

        STORAGE_PROTOCOL_DATA_DESCRIPTOR descriptor{};
        if (received < sizeof(descriptor) || received > buffer.size())
            throw std::runtime_error("Truncated NVMe property descriptor");
        std::memcpy(&descriptor, buffer.data(), sizeof(descriptor));
        const auto& out = descriptor.ProtocolSpecificData;
        const auto available = received - responseOffset;
        if (descriptor.Version != sizeof(descriptor) || descriptor.Size != sizeof(descriptor) ||
            out.ProtocolType != ProtocolTypeNvme || out.DataType != type ||
            out.ProtocolDataOffset < sizeof(protocol) || out.ProtocolDataOffset > available ||
            out.ProtocolDataLength < length || out.ProtocolDataLength > available - out.ProtocolDataOffset)
            throw std::runtime_error("Invalid NVMe property descriptor");
        auto start = buffer.begin() + responseOffset + out.ProtocolDataOffset;
        return Bytes(start, start + length);
    }
    HANDLE handle_;
};
}

std::unique_ptr<Drive> openNative(const std::string& path) {
    return std::make_unique<WindowsDrive>(path);
}
}
