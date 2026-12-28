#include <rawdecode/file_source.h>

#include <chrono>
#include <cstdio>

const char * describe(std::optional<bool> value)
{
    return !value ? "unknown" : *value ? "yes" : "no";
}

const char * describe(std::optional<rawdecode::ColourSpace> value)
{
    return !value ? "unknown" : *value == rawdecode::ColourSpace::Srgb ? "sRGB" : "Adobe RGB";
}

int main(int argc, char ** argv)
{
    int failures = 0;
    for (int i = 1; i < argc; ++i)
    {
        rawdecode::RawFile raw;
        rawdecode::Status status = raw.open(rawdecode::openSource(argv[i]));
        const rawdecode::Info & info = raw.info();
        std::vector<uint16_t> mosaic;
        const auto start = std::chrono::steady_clock::now();
        if (status == rawdecode::Status::Ok)
            status = raw.decode(mosaic);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (status != rawdecode::Status::Ok)
        {
            std::printf("%s: %s (%s)\n", argv[i], rawdecode::toString(status), raw.message().c_str());
            ++failures;
            continue;
        }
        uint64_t sum = 0;
        for (uint16_t v : mosaic)
            sum += v;
        std::printf("%s\n  %s %s, %dx%d, crop %d,%d %dx%d, black %g, white %g, wb %.3f %.3f, mean %.3f, decoded in %.2f s\n",
            argv[i], info.make.c_str(), info.model.c_str(), info.width, info.height, info.crop.x, info.crop.y,
            info.crop.width, info.crop.height, info.black[0], info.white, info.wb_gain[0], info.wb_gain[2],
            double(sum) / double(mosaic.size()), seconds);
        std::printf("  style %s, tones adjusted: %s, creative filter: %s, previews in %s\n", info.picture_style.c_str(),
            describe(info.tone_adjusted), describe(info.has_creative_filter), describe(info.preview_colour_space));
        for (const rawdecode::WhiteBalancePreset & p : info.wb_presets)
            std::printf("  %5.0f K: %.3f %.3f\n", p.temperature, p.gain[0], p.gain[2]);
        for (const rawdecode::Preview & p : info.previews)
            std::printf("  preview %dx%d, %u bytes\n", p.width, p.height, p.size);
    }
    return failures;
}
