#include <bit>
#include <rawio/photo_files.h>
#include <photo_builder.h>

namespace
{
const uint16_t LIST_1 = 0xC740, LIST_2 = 0xC741, LIST_3 = 0xC74E;
const uint32_t OPTIONAL = 1;

void put32(Bytes & out, uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(uint8_t(value >> shift));
}

void put64(Bytes & out, double value)
{
    const uint64_t bits = std::bit_cast<uint64_t>(value);
    put32(out, uint32_t(bits >> 32));
    put32(out, uint32_t(bits));
}

Bytes opcode(uint32_t id, const Bytes & data, uint32_t flags = 0)
{
    Bytes out;
    for (const uint32_t value : {id, 0x01030000u, flags, uint32_t(data.size())})
        put32(out, value);
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

/// Two by two points in the corners of the active area, which has 60 x 44 pixels.
Bytes gainMap(uint32_t top, uint32_t left, uint32_t pitch, uint32_t planes, const std::vector<float> & gains, uint32_t bottom = 44)
{
    Bytes data;
    for (const uint32_t value : {top, left, bottom, 60u, 0u, planes, pitch, pitch, 2u, 2u})
        put32(data, value);
    for (const double value : {1.0, 1.0, 0.0, 0.0})
        put64(data, value);
    put32(data, 1);
    for (const float gain : gains)
        put32(data, std::bit_cast<uint32_t>(gain));
    return opcode(9, data);
}

Bytes list(const std::vector<Bytes> & opcodes)
{
    Bytes out;
    put32(out, uint32_t(opcodes.size()));
    for (const Bytes & part : opcodes)
        out.insert(out.end(), part.begin(), part.end());
    return out;
}

class DngCorrections : public testing::Test
{
protected:
    model::PhotoInfo read(uint16_t tag, const std::vector<Bytes> & opcodes)
    {
        const model::PhotoId photo{folder.write("a.dng", makeDng(testSamples(), [&](Directory & root) { root.bytes(tag, list(opcodes), 7); }))};
        auto info = photos.readInfo(photo);
        EXPECT_TRUE(info) << info.error().message;
        return info.value_or(model::PhotoInfo{});
    }

    TemporaryFolder folder;
    rawio::PhotoFiles photos{fromDisk()};
};

const std::vector<float> TWICE_IN_A_CORNER{2.0f, 1.0f, 1.0f, 1.0f}, ONES(4, 1.0f);
}

TEST_F(DngCorrections, GainMapsOfAMosaicGoToTheirColours)
{
    const auto info = read(LIST_2, {gainMap(0, 0, 2, 1, TWICE_IN_A_CORNER), gainMap(0, 1, 2, 1, {1.5f, 1.0f, 1.0f, 1.0f}),
        gainMap(1, 0, 2, 1, {1.5f, 1.0f, 1.0f, 1.0f}), gainMap(1, 1, 2, 1, {1.0f, 1.0f, 1.0f, 3.0f})});
    EXPECT_TRUE(info.not_applied.empty());
    ASSERT_TRUE(info.gains);
    EXPECT_TRUE(info.gains->at({0.0, 0.0}).isApprox(Eigen::Array3f(2.0f, 1.5f, 1.0f)));
    EXPECT_TRUE(info.gains->at({1.0, 1.0}).isApprox(Eigen::Array3f(1.0f, 1.0f, 3.0f)));
    EXPECT_TRUE(info.gains->at({0.5, 0.0}).isApprox(Eigen::Array3f(1.5f, 1.25f, 1.0f)));
}

TEST_F(DngCorrections, NeutralGainMapsNeedNothing)
{
    const auto info = read(LIST_2, {gainMap(0, 0, 2, 1, ONES, 20)});
    EXPECT_TRUE(info.not_applied.empty());
    EXPECT_FALSE(info.gains);
}

TEST_F(DngCorrections, WhatCannotBeAppliedIsReportedUnlessItIsOptional)
{
    const std::vector<std::string> gain_map{"GainMap"};
    EXPECT_EQ(read(LIST_2, {gainMap(0, 0, 2, 1, TWICE_IN_A_CORNER, 20)}).not_applied, gain_map);
    EXPECT_EQ(read(LIST_2, {gainMap(0, 1, 2, 1, TWICE_IN_A_CORNER)}).not_applied, gain_map) << "only one of the greens";
    const Bytes unknown{0, 0, 0, 1};
    EXPECT_EQ(read(LIST_1, {opcode(77, unknown)}).not_applied, std::vector<std::string>{"opcode 77"});
    EXPECT_EQ(read(LIST_3, {opcode(77, unknown), opcode(78, unknown, OPTIONAL)}).not_applied, std::vector<std::string>{"opcode 77"});
}

TEST_F(DngCorrections, FinishedColoursAreReadWithTheirGainMap)
{
    const std::vector<uint16_t> colours(size_t(RAW_WIDTH * RAW_HEIGHT * 3), 10000);
    const model::PhotoId photo{folder.write("a.dng", makeDng(colours, [&](Directory & root) {
        root.shorts(0x0106, {34892}).shorts(0x0102, {16, 16, 16}).shorts(0x0115, {3}).remove(0x828D).remove(0x828E)
            .longs(0xC61A, {0, 0, 0}).longs(0xC61D, {65535, 65535, 65535})
            .bytes(LIST_2, list({gainMap(0, 0, 1, 3, TWICE_IN_A_CORNER), opcode(77, {0, 0, 0, 1})}), 7);
    }))};
    const auto info = photos.readInfo(photo);
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_FALSE(info->gains);
    EXPECT_EQ(info->not_applied, std::vector<std::string>{"opcode 77"});
    const auto data = photos.readSensorData(photo);
    ASSERT_TRUE(data) << data.error().message;
    const std::vector<uint16_t> read = toShorts(*data);
    EXPECT_NEAR(read[0], 20000, 400);
    EXPECT_NEAR(read[59 * 3 + 1], 10000, 100);
    EXPECT_NEAR(read.back(), 10000, 2);
}
