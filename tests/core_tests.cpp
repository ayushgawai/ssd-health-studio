#include "core/simulator.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <stdexcept>

using namespace ssd;

TEST(Smart, ReadsFieldsAtWireOffsets) {
    Bytes raw(512, 0);
    raw[1] = 0x37;
    raw[2] = 0x01;
    raw[3] = 96;
    raw[4] = 10;
    raw[5] = 137;
    raw[128] = 1;
    raw[129] = 2;
    raw[160] = 0xff;
    const auto h = parseSmart(raw);
    ASSERT_TRUE(h.temperatureC.has_value());
    EXPECT_NEAR(*h.temperatureC, 37.85, 0.000001);
    EXPECT_EQ(137u, h.percentageUsed);
    EXPECT_EQ(96u, h.availableSpare);
    EXPECT_EQ("513", h.powerOnHours);
    EXPECT_EQ("255", h.mediaErrors);
}

TEST(Smart, PreservesFullWidthCounters) {
    Bytes raw(512);
    std::fill_n(raw.begin() + 160, 16, 0xff);
    raw[136] = 1;
    const auto h = parseSmart(raw);
    EXPECT_EQ("340282366920938463463374607431768211455", h.mediaErrors);
    EXPECT_EQ("18446744073709551616", h.powerOnHours);
}

TEST(Smart, UnreportedTemperatureAndZeroCounters) {
    auto h = parseSmart(Bytes(512));
    EXPECT_FALSE(h.temperatureC.has_value());
    EXPECT_EQ("0", h.mediaErrors);
    EXPECT_EQ("0", h.powerOnHours);
}

TEST(Parser, RejectsIncompletePayloads) {
    EXPECT_THROW(parseSmart(Bytes(511)), std::runtime_error);
    EXPECT_THROW(parseIdentify(Bytes(4095)), std::runtime_error);
}

TEST(Identify, TrimsFixedWidthWithoutBleedingAcrossFields) {
    Bytes raw(4096, ' ');
    std::fill_n(raw.begin() + 4, 20, 'S');
    raw[25] = 'M';
    raw[26] = 0;
    raw[27] = 'X';
    raw[64] = 'R';
    const auto id = parseIdentify(raw);
    EXPECT_EQ(std::string(20, 'S'), id.serial);
    EXPECT_EQ("M", id.model);
    EXPECT_EQ("R", id.revision);
}

TEST(Simulator, ReadFailureIsConsumedAndNextSampleRecovers) {
    SimulatedDrive drive;
    drive.inject(Fault::Read);
    EXPECT_THROW(poll(drive), std::runtime_error);
    const auto s = poll(drive);
    EXPECT_EQ("Studio NVMe 1 TB", s.controller.model);
    EXPECT_EQ("12480", s.health.powerOnHours);
    EXPECT_EQ("1", s.health.mediaErrors);
}

class Firmware : public ::testing::Test {
protected:
    SimulatedDrive drive;
    const Bytes image{'a', 'b', 'c'};
    const std::string digest = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
};

TEST_F(Firmware, Sha256MatchesFipsVectorsAcrossPaddingBoundary) {
    const std::string twoBlock = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    EXPECT_EQ("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
              sha256(Bytes(twoBlock.begin(), twoBlock.end())));
}

TEST_F(Firmware, VerifiesPublishedDigestAndChangesSlots) {
    EXPECT_EQ(digest, sha256(image));
    auto uppercase = digest;
    std::transform(uppercase.begin(), uppercase.end(), uppercase.begin(), [](char c) {
        return c >= 'a' && c <= 'f' ? static_cast<char>(c - 'a' + 'A') : c;
    });
    const auto result = update(drive, image, uppercase);
    EXPECT_TRUE(result.succeeded());
    EXPECT_EQ((std::vector<Stage>{Stage::Verify, Stage::Download, Stage::Commit, Stage::Complete}), result.stages);
    EXPECT_EQ(2, drive.activeSlot());
    EXPECT_EQ(digest.substr(0, 8), parseIdentify(drive.identify()).revision);
    EXPECT_TRUE(update(drive, image, digest).succeeded());
    EXPECT_EQ(1, drive.activeSlot());
}

TEST_F(Firmware, BadDigestNeverReachesDownload) {
    for (const std::string& bad : {std::string("abc"), std::string(64, 'z'), std::string(64, '0')}) {
        const auto result = update(drive, image, bad);
        EXPECT_EQ((std::vector<Stage>{Stage::Verify, Stage::Failed}), result.stages);
        EXPECT_FALSE(result.error.empty());
        EXPECT_EQ(1, drive.activeSlot());
    }
}

TEST_F(Firmware, RefusesEmptyAndOversizedPayloads) {
    EXPECT_FALSE(update(drive, {}, digest).succeeded());
    EXPECT_FALSE(update(drive, Bytes(maxImageBytes + 1), digest).succeeded());
    EXPECT_EQ("1.04", parseIdentify(drive.identify()).revision);
}

TEST_F(Firmware, InterruptedOrCorruptedDownloadRollsBackBeforeCommit) {
    for (Fault fault : {Fault::Download, Fault::Corrupt}) {
        drive.inject(fault);
        const auto result = update(drive, image, digest);
        EXPECT_EQ((std::vector<Stage>{Stage::Verify, Stage::Download, Stage::Rollback, Stage::Failed}), result.stages);
        EXPECT_EQ(1, drive.activeSlot());
        EXPECT_EQ("1.04", parseIdentify(drive.identify()).revision);
    }
    EXPECT_TRUE(update(drive, image, digest).succeeded());
}

TEST_F(Firmware, LateCommitFailureRestoresPreviousActiveRevision) {
    ASSERT_TRUE(update(drive, image, digest).succeeded());
    const Bytes next{'v', '2'};
    const auto nextDigest = sha256(next);
    drive.inject(Fault::Commit);
    const auto result = update(drive, next, nextDigest);
    EXPECT_EQ((std::vector<Stage>{Stage::Verify, Stage::Download, Stage::Commit, Stage::Rollback, Stage::Failed}), result.stages);
    EXPECT_EQ(2, drive.activeSlot());
    EXPECT_EQ(digest.substr(0, 8), parseIdentify(drive.identify()).revision);
    EXPECT_TRUE(update(drive, next, nextDigest).succeeded());
    EXPECT_EQ(1, drive.activeSlot());
    EXPECT_EQ(nextDigest.substr(0, 8), parseIdentify(drive.identify()).revision);
}
