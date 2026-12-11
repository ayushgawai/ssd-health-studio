#include "core/firmware.h"
#include "core/simulator.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>

namespace ssd {
const char* stageName(Stage stage) {
    switch (stage) {
    case Stage::Verify:   return "verify";
    case Stage::Download: return "download";
    case Stage::Commit:   return "commit";
    case Stage::Rollback: return "rollback";
    case Stage::Failed:   return "failed";
    case Stage::Complete: return "complete";
    }
    return "unknown";
}

Bytes readImage(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot open firmware image");
    const std::streamoff size = input.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>(maxImageBytes))
        throw std::runtime_error("Firmware image must contain 1 byte to 16 MiB");
    Bytes image(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(image.data()), size) || input.peek() != std::ifstream::traits_type::eof())
        throw std::runtime_error("Firmware image changed or could not be read");
    return image;
}

// FIPS 180-4 SHA-256. Kept in-tree so the core builds on Windows CI without OpenSSL.
std::string sha256(const Bytes& image) {
    static constexpr std::uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                          0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    Bytes data = image;
    const std::uint64_t bits = std::uint64_t(image.size()) * 8;
    data.push_back(0x80);
    while (data.size() % 64 != 56) data.push_back(0);
    for (int i = 7; i >= 0; --i) data.push_back(static_cast<std::uint8_t>(bits >> (i * 8)));
    const auto rotr = [](std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (std::size_t block = 0; block < data.size(); block += 64) {
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            const auto* p = &data[block + 4 * i];
            w[i] = std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8 | p[3];
        }
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t v[8];
        std::copy_n(h, 8, v);
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t t1 = v[7] + (rotr(v[4], 6) ^ rotr(v[4], 11) ^ rotr(v[4], 25)) +
                                     ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            const std::uint32_t t2 = (rotr(v[0], 2) ^ rotr(v[0], 13) ^ rotr(v[0], 22)) +
                                     ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            std::copy_backward(v, v + 7, v + 8);
            v[4] += t1;
            v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    }
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (std::uint32_t word : h)
        for (int shift = 28; shift >= 0; shift -= 4) result.push_back(hex[(word >> shift) & 15]);
    return result;
}

UpdateResult update(SimulatedDrive& drive, const Bytes& image, const std::string& expectedHash) {
    UpdateResult result{{Stage::Verify}, {}};
    const int previous = drive.activeSlot();
    try {
        if (image.empty() || image.size() > maxImageBytes) throw std::runtime_error("Invalid firmware image size");
        std::string expected = expectedHash;
        if (expected.size() != 64 || expected.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
            throw std::runtime_error("Expected SHA-256 must contain 64 hexadecimal digits");
        std::transform(expected.begin(), expected.end(), expected.begin(), [](unsigned char c) { return std::tolower(c); });
        if (sha256(image) != expected) throw std::runtime_error("Image SHA-256 mismatch");
        result.stages.push_back(Stage::Download);
        drive.download(image);
        if (sha256(drive.staging_) != expected) throw std::runtime_error("Downloaded image SHA-256 mismatch");
        result.stages.push_back(Stage::Commit);
        drive.commit(3 - previous, expected);
        result.stages.push_back(Stage::Complete);
    } catch (const std::exception& e) {
        if (result.stages.back() != Stage::Verify) {
            drive.rollback(previous);
            result.stages.push_back(Stage::Rollback);
        }
        result.error = e.what();
        result.stages.push_back(Stage::Failed);
    }
    return result;
}
}
