#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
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

using model::isJpegName;
/// Also raw files of cameras that PixelLight cannot read.
bool isRawName(const std::filesystem::path & name);
bool isVideoName(const std::filesystem::path & name);
/// Without regard to upper and lower case in ASCII, as Windows sees names.
bool isSameName(const std::filesystem::path & a, const std::filesystem::path & b);

/// The name of a new folder for tidied JPEGs, beside their photos.
inline constexpr std::string_view JPEG_SUBFOLDER = "JPEG";
/// Also "jpg", as other programs and people call it. In upper or lower case.
bool isJpegSubfolder(const std::filesystem::path & name);
/// The folder for JPEGs in another one, "JPEG" before "jpg". Empty when there is none or only a link.
model::Result<std::filesystem::path> findJpegSubfolder(FileSystem & files, const std::filesystem::path & folder);

/// The usual name of the folder for exported photos, beside them.
inline constexpr std::string_view EXPORT_SUBFOLDER = "Export";

/// Tells only by the names which JPEGs of a folder belong to a raw file, also of a kind that cannot be read. The others are
/// photos of their own. A JPEG in a folder "JPEG" or "jpg" can also belong to a raw file around that folder.
class RawNames
{
public:
    /// The names are those in the folder. With exports, also a JPEG in a folder for exported photos can belong to a raw
    /// file around it. With a start, only JPEGs that begin with it are asked for later.
    static model::Result<RawNames> read(FileSystem & files, const std::filesystem::path & folder,
        const std::vector<std::filesystem::path> & names, bool with_exports = false, const std::filesystem::path & start = {});

    /// The raw file of a JPEG, null when there is none.
    const std::filesystem::path * of(const std::filesystem::path & jpeg) const;
private:
    void add(const std::filesystem::path & folder, const std::vector<std::filesystem::path> & names);

    std::map<std::filesystem::path::string_type, std::filesystem::path> m_raws;
};

/// Fails with InvalidValue when the JPEG belongs to a raw file.
model::Result<void> checkLoneJpeg(FileSystem & files, const std::filesystem::path & jpeg);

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
    /// Also those in the subfolder for JPEGs. The names that begin with the one of the photo are enough. A name that is there twice is doubtful, also when one of the two raw files or
    /// JPEGs is in the subfolder.
    model::Result<std::vector<PairedJpeg>> findWithTidied(const model::PhotoId & photo,
        const std::vector<std::filesystem::path> & names);
    /// NotFound when there is no photo with this name beside the JPEG.
    model::Result<PairedJpeg> check(const std::filesystem::path & jpeg);
private:
    /// The names beside the JPEG, and all that could belong to it or the photo.
    std::optional<PairDoubt> doubt(const PairedJpeg & pair, const std::vector<std::filesystem::path> & names,
        const std::vector<std::filesystem::path> & all_names);
    std::vector<PairedJpeg> pairsIn(const std::filesystem::path & folder, const model::PhotoId & photo,
        const std::vector<std::filesystem::path> & names, const std::vector<std::filesystem::path> & all_names);

    std::shared_ptr<FileSystem> m_files;
    std::shared_ptr<model::PhotoSource> m_source;
    std::shared_ptr<ExportFiles> m_exports;
};
}
