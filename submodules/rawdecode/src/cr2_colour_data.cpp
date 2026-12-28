#include "cr2_colour_data.h"

#include <algorithm>
#include "camera_matrices.h"

namespace rawdecode
{

namespace
{
/// Positions in Canon's ColorData array of 16-bit words, which differ between generations of cameras.
struct ColourDataLayout
{
    size_t count;
    uint16_t black;
    uint16_t white; /// 0: not stored
    uint16_t presets;
    int level_bits = 0; /// the levels are for samples of so many bits. 0: for those of the file
    int64_t version = 0; /// the first word, only given when the count is not enough
    uint16_t as_shot = 63;
    uint16_t stride = 5; /// from one white balance to the next. The last word is its temperature
};
const int64_t COMPACT = 0xFFFD;
const int64_t NEWER_COMPACT = 0xFFFC;
const ColourDataLayout LAYOUTS[] = {
    {692, 231, 0, 83},      /// 40D
    {796, 196, 0, 78},      /// 5D, 30D, 400D, 1D Mark II N
    {1227, 231, 697, 83, 14}, /// 450D, and the 1000D, which has 12 bits
    {1250, 231, 720, 83},   /// 5D Mark II, 50D
    {1251, 231, 720, 83},   /// 500D
    {1273, 251, 484, 103},  /// 600D
    {1275, 251, 484, 103},  /// 1200D
    {1312, 276, 509, 128},  /// 5D Mark III, 650D, 700D, M
    {1313, 276, 509, 128},  /// 6D, 70D, 100D, M2
    {1316, 276, 509, 128},  /// 1D X
    {1337, 231, 720, 83},   /// 7D, 1D Mark IV
    {1338, 231, 720, 83},   /// 550D
    {1346, 231, 724, 83},   /// 60D, 1100D
    {1353, 326, 561, 133},  /// 1300D, 2000D, 4000D
    {1506, 276, 733, 128},  /// 7D Mark II, 750D, 760D
    {1560, 326, 783, 133},  /// 5DS
    {1592, 326, 783, 133},  /// 5D Mark IV, 80D, 1D X Mark II
    {1602, 326, 783, 133},  /// 77D, 200D, 800D, 6D Mark II
    {2560, 264, 0, 91, 0, COMPACT, 71},              /// M3, M10, most PowerShots
    {2560, 333, 1386, 103, 0, NEWER_COMPACT, 71, 8}, /// M5, M6, M100, PowerShots since 2016
};
/// The matrix that rawio takes for EOS cameras without one is made for these.
const std::string_view CAMERAS_OF_FALLBACK[] = {"Canon EOS 77D", "Canon EOS 9000D", "Canon EOS 800D", "Canon EOS Rebel T7i",
    "Canon EOS REBEL T7i", "Canon EOS Kiss X9i", "Canon EOS 700D", "Canon EOS Rebel T5i", "Canon EOS REBEL T5i", "Canon EOS Kiss X7i"};
const size_t PRESET_COUNT = 4;
const size_t COMPACT_BYTES = 5120;

/// Compact cameras store the words as bytes.
std::vector<int64_t> readWords(const Ifd & notes)
{
    const std::vector<int64_t> data = notes.values(0x4001);
    if (data.size() != COMPACT_BYTES)
        return data;
    std::vector<int64_t> words(COMPACT_BYTES / 2);
    for (size_t i = 0; i < words.size(); ++i)
        words[i] = data[i * 2] | data[i * 2 + 1] << 8;
    return words;
}
}

void readCr2ColourData(const Ifd & notes, const std::function<int()> & sample_bits, Info & info)
{
    if (!notes.has(0x4001))
        throw Error(Status::Unsupported, "no colour data in the CR2 file of " + info.model);
    const std::vector<int64_t> v = readWords(notes);
    const auto layout = std::ranges::find_if(LAYOUTS, [&](const ColourDataLayout & l) {
        return l.count == v.size() && (!l.version || l.version == v[0]);
    });
    if (layout == std::end(LAYOUTS))
        throw Error(Status::Unsupported, "unknown colour data layout (" + std::to_string(v.size()) + ") of " + info.model);

    const int64_t * wb = &v[layout->as_shot];
    setWhiteBalance(info, double(wb[0]), (wb[1] + wb[2]) / 2.0, double(wb[3]));
    for (size_t i = 0; i < PRESET_COUNT; ++i)
    {
        const int64_t * p = &v[layout->presets + i * layout->stride];
        const int64_t temperature = p[layout->stride - 1];
        if (temperature >= 2000 && temperature <= 12000)
            addPreset(info, float(temperature), double(p[0]), (p[1] + p[2]) / 2.0, double(p[3]));
    }

    const CameraMatrix * listed = findCameraMatrix(info.model);
    if (listed || layout->version)
        setListedMatrix(info);
    else
        info.approximate_colours = !std::ranges::contains(CAMERAS_OF_FALLBACK, info.model);
    info.xyz_to_camera.reset();

    const int bits = layout->level_bits || !layout->white ? sample_bits() : 0;
    const float scale = layout->level_bits ? 1.0f / float(1 << std::max(layout->level_bits - bits, 0)) : 1.0f;
    const int64_t * black = &v[layout->black];
    setBayerBlack(info, {float(black[0]) * scale, float(black[1]) * scale, float(black[2]) * scale, float(black[3]) * scale});
    if (layout->white)
        info.white = float(v[layout->white]) * scale;
    else
        info.white = listed && listed->white ? float(listed->white) : float((1 << bits) - 1);
}

}
