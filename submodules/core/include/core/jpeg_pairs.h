#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>
#include <model/error.h>
#include <model/photo.h>
#include "core/export_files.h"
#include "core/file_system.h"

namespace core
{
/// Why a JPEG with the name of a photo is perhaps not the one the camera wrote with it.
enum class PairDoubt
{
    SeveralPhotos,
    SeveralJpegs,
    HasOwnFiles,
    IsLink,
    OtherFileTime,
    Exported,
    ExportsUnknown,
    OtherProgram,
    JpegUnreadable,
    PhotoUnreadable,
    NoCaptureData,
    OtherCaptureTime,
    OtherCamera
};

std::string_view describe(PairDoubt doubt);

struct PairedJpeg
{
    std::filesystem::path jpeg;
    std::filesystem::path photo;
    uint64_t size = 0; /// of the JPEG
    std::optional<PairDoubt> doubt = {}; /// empty: surely the JPEG of the camera
};

/// ".jpg" or ".jpeg" in any case.
bool isJpegName(const std::filesystem::path & name);
/// Also raw files of cameras that PixelLight cannot read.
bool isRawName(const std::filesystem::path & name);
/// Without regard to upper and lower case in ASCII, as Windows sees names.
bool isSameName(const std::filesystem::path & a, const std::filesystem::path & b);

/// Finds JPEGs with the same name as a photo beside them. Calls block, so they belong on a worker, and only read.
class JpegPairs
{
public:
    /// Without the list of exports every pair is doubtful.
    JpegPairs(std::shared_ptr<FileSystem> files, std::shared_ptr<model::PhotoSource> source,
        std::shared_ptr<ExportFiles> exports);

    model::Result<std::vector<PairedJpeg>> find(const std::filesystem::path & folder);
    /// The names are all those in the folder of the photo.
    std::vector<PairedJpeg> findOf(const model::PhotoId & photo, const std::vector<std::filesystem::path> & names);
    /// NotFound when there is no photo with this name beside the JPEG.
    model::Result<PairedJpeg> check(const std::filesystem::path & jpeg);
private:
    std::optional<PairDoubt> doubt(const PairedJpeg & pair, const std::vector<std::filesystem::path> & names);

    std::shared_ptr<FileSystem> m_files;
    std::shared_ptr<model::PhotoSource> m_source;
    std::shared_ptr<ExportFiles> m_exports;
};
}
