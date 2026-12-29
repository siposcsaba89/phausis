#include "core/jpeg_pairs.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include "core/edit_files.h"
#include "file_names.h"
#include <model/append.h>
#include <model/program_name.h>

namespace fs = std::filesystem;

namespace core
{
namespace
{
/// The camera writes the two files one after the other.
const std::chrono::seconds MAX_TIME_BETWEEN{5};
/// Those that Phausis cannot read.
const std::array<std::string_view, 19> OTHER_RAW_EXTENSIONS = {".3fr", ".crw", ".dcr", ".erf", ".gpr", ".iiq", ".kdc",
    ".mef", ".mos", ".mrw", ".nrw", ".raw", ".rw2", ".rwl", ".sr2", ".srf", ".srw", ".x3f", ".fff"};
const std::array<std::string_view, 13> VIDEO_EXTENSIONS = {".mp4", ".mov", ".avi", ".mts", ".m2ts", ".m4v", ".mxf", ".mpg",
    ".mpeg", ".3gp", ".mkv", ".wmv", ".crm"};

using Text = fs::path::string_type;

Text lowerCase(fs::path name)
{
    Text text = name.make_preferred().native();
    for (auto & c : text)
        if (c >= 'A' && c <= 'Z')
            c = Text::value_type(c - 'A' + 'a');
    return text;
}

bool hasExtension(const fs::path & name, std::span<const std::string_view> extensions)
{
    const Text extension = lowerCase(name.extension());
    return std::ranges::any_of(extensions, [&](std::string_view known) { return fs::path(known).native() == extension; });
}

/// Cameras write nothing, a version or their own name. Programs for photos keep the other data of the camera.
bool isFromCamera(const model::JpegInfo & jpeg)
{
    const std::string & software = jpeg.software;
    return software.empty() || software.starts_with("Ver") || software.starts_with("Digital Camera") ||
        software.starts_with("DIGITAL CAMERA") ||
        (!jpeg.metadata.model.empty() && software.contains(jpeg.metadata.model));
}

std::chrono::nanoseconds distance(int64_t a, int64_t b)
{
    return std::chrono::abs(std::chrono::nanoseconds(fs::file_time_type::duration(a - b)));
}
}

std::string_view describe(PairDoubt doubt)
{
    switch (doubt)
    {
    case PairDoubt::SeveralPhotos: return "several raw files have this name";
    case PairDoubt::SeveralJpegs: return "several JPEG files have this name";
    case PairDoubt::HasOwnFiles: return "another file belongs to this JPEG";
    case PairDoubt::IsLink: return "one of the two files is only a link";
    case PairDoubt::OtherFileTime: return "the two files were not written at the same time";
    case PairDoubt::Exported: return "Phausis has exported it";
    case PairDoubt::ExportsUnknown: return "the list of exported files cannot be read";
    case PairDoubt::OtherProgram: return "another program than the camera has written it";
    case PairDoubt::JpegUnreadable: return "the JPEG cannot be read";
    case PairDoubt::PhotoUnreadable: return "the raw file cannot be read";
    case PairDoubt::NoCaptureData: return "one of the two files does not say when or with which camera it was taken";
    case PairDoubt::OtherCaptureTime: return "the two photos were taken at different times";
    case PairDoubt::OtherCamera: return "the two photos are from different cameras";
    }
    std::unreachable();
}

bool isRawName(const fs::path & name)
{
    return hasExtension(name, photoExtensions()) || hasExtension(name, OTHER_RAW_EXTENSIONS);
}

bool isVideoName(const fs::path & name)
{
    return hasExtension(name, VIDEO_EXTENSIONS);
}

bool isSameName(const fs::path & a, const fs::path & b)
{
    return lowerCase(a) == lowerCase(b);
}

bool isJpegSubfolder(const fs::path & name)
{
    return isSameName(name, JPEG_SUBFOLDER) || isSameName(name, "jpg");
}

model::Result<fs::path> findJpegSubfolder(FileSystem & files, const fs::path & folder)
{
    return files.folderNames(folder, "JP").transform([&](std::vector<fs::path> && names) {
        std::erase_if(names, [](const fs::path & name) { return !isJpegSubfolder(name); });
        const auto distance = [](const fs::path & name) {
            return name == JPEG_SUBFOLDER ? 0 : isSameName(name, JPEG_SUBFOLDER) ? 1 : 2;
        };
        return names.empty() ? fs::path() : folder / *std::ranges::min_element(names, {}, distance);
    });
}

model::Result<RawNames> RawNames::read(FileSystem & files, const fs::path & folder, const std::vector<fs::path> & names,
    bool with_exports, const fs::path & start)
{
    RawNames result;
    result.add(folder, names);
    if (!isJpegSubfolder(folder.filename()) && !(with_exports && isSameName(folder.filename(), EXPORT_SUBFOLDER)))
        return result;
    return files.fileNames(folder.parent_path(), start).transform([&](const std::vector<fs::path> & around) {
        result.add(folder.parent_path(), around);
        return std::move(result);
    });
}

void RawNames::add(const fs::path & folder, const std::vector<fs::path> & names)
{
    for (const fs::path & name : names)
        if (isRawName(name))
        {
            const auto [known, is_new] = m_raws.emplace(nameKey(name.stem()), folder / name);
            if (!is_new && !isPhotoName(known->second.filename()) && isPhotoName(name))
                known->second = folder / name;
        }
}

const fs::path * RawNames::of(const fs::path & jpeg) const
{
    const auto raw = m_raws.find(nameKey(jpeg.stem()));
    return raw == m_raws.end() ? nullptr : &raw->second;
}

model::Result<void> checkLoneJpeg(FileSystem & files, const fs::path & jpeg)
{
    const auto names = files.fileNames(jpeg.parent_path(), jpeg.stem());
    if (!names)
        return std::unexpected(names.error());
    const auto raws = RawNames::read(files, jpeg.parent_path(), *names, false, jpeg.stem());
    if (!raws)
        return std::unexpected(raws.error());
    if (const fs::path * raw = raws->of(jpeg))
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue,
            std::format("the JPEG belongs to the raw photo {}, use that one", toUtf8(*raw))});
    return {};
}

JpegPairs::JpegPairs(std::shared_ptr<FileSystem> files, std::shared_ptr<model::PhotoSource> source,
    std::shared_ptr<ExportFiles> exports) :
    m_files(std::move(files)), m_source(std::move(source)), m_exports(std::move(exports))
{
}

model::Result<std::vector<PairedJpeg>> JpegPairs::find(const fs::path & folder)
{
    auto names = m_files->fileNames(folder);
    if (!names)
        return std::unexpected(names.error());
    std::ranges::sort(*names);
    std::vector<PairedJpeg> result;
    for (const fs::path & name : *names)
        if (isPhotoName(name))
            for (PairedJpeg & pair : findOf({folder / name}, *names))
                if (!std::ranges::contains(result, pair.jpeg, &PairedJpeg::jpeg))
                    result.push_back(std::move(pair));
    return result;
}

std::vector<PairedJpeg> JpegPairs::findOf(const model::PhotoId & photo, const std::vector<fs::path> & names)
{
    return pairsIn(photo.path.parent_path(), photo, names, names);
}

model::Result<std::vector<PairedJpeg>> JpegPairs::findWithTidied(const model::PhotoId & photo,
    const std::vector<fs::path> & names)
{
    const fs::path folder = photo.path.parent_path();
    const auto subfolder = findJpegSubfolder(*m_files, folder);
    if (!subfolder)
        return std::unexpected(subfolder.error());
    const auto tidied = subfolder->empty() ? std::vector<fs::path>() : m_files->fileNames(*subfolder, photo.path.stem());
    if (!tidied)
        return std::unexpected(tidied.error());
    std::vector<fs::path> all_names = names;
    model::append(all_names, *tidied);
    if (isJpegSubfolder(folder.filename()))
    {
        const auto around = m_files->fileNames(folder.parent_path(), photo.path.stem());
        if (!around)
            return std::unexpected(around.error());
        std::ranges::copy_if(*around, std::back_inserter(all_names), isRawName);
    }
    std::vector<PairedJpeg> result = pairsIn(folder, photo, names, all_names);
    model::append(result, pairsIn(*subfolder, photo, *tidied, all_names));
    return result;
}

std::vector<PairedJpeg> JpegPairs::pairsIn(const fs::path & folder, const model::PhotoId & photo,
    const std::vector<fs::path> & names, const std::vector<fs::path> & all_names)
{
    std::vector<PairedJpeg> result;
    for (const fs::path & name : names)
    {
        if (!isJpegName(name) || name.stem() != photo.path.stem())
            continue;
        PairedJpeg pair{folder / name, photo.path};
        pair.size = m_files->size(pair.jpeg).value_or(0);
        pair.doubt = doubt(pair, names, all_names);
        result.push_back(std::move(pair));
    }
    return result;
}

model::Result<PairedJpeg> JpegPairs::check(const fs::path & jpeg)
{
    const auto names = m_files->fileNames(jpeg.parent_path());
    if (!names)
        return std::unexpected(names.error());
    if (isJpegName(jpeg) && std::ranges::contains(*names, jpeg.filename()))
        for (const fs::path & name : *names)
            if (isPhotoName(name) && name.stem() == jpeg.stem())
            {
                PairedJpeg pair{jpeg, jpeg.parent_path() / name, m_files->size(jpeg).value_or(0)};
                pair.doubt = doubt(pair, *names, *names);
                return pair;
            }
    return std::unexpected(model::Error{model::ErrorCode::NotFound,
        toUtf8(jpeg) + " is not a JPEG with a raw file of the same name beside it"});
}

std::optional<PairDoubt> JpegPairs::doubt(const PairedJpeg & pair, const std::vector<fs::path> & names,
    const std::vector<fs::path> & all_names)
{
    const auto count = [&](bool (*has_kind)(const fs::path &)) {
        return std::ranges::count_if(all_names, [&](const fs::path & name) {
            return has_kind(name) && isSameName(name.stem(), pair.jpeg.stem());
        });
    };
    if (count(isRawName) != 1)
        return PairDoubt::SeveralPhotos;
    if (count(isJpegName) != 1)
        return PairDoubt::SeveralJpegs;
    const Text start = lowerCase(fs::path(pair.jpeg.filename()) += ".");
    if (std::ranges::any_of(names, [&](const fs::path & name) { return lowerCase(name).starts_with(start); }))
        return PairDoubt::HasOwnFiles;
    if (pair.jpeg.parent_path() != pair.photo.parent_path() && std::ranges::any_of(names, [&](const fs::path & name) {
            return isSameName(name, fs::path(pair.jpeg.stem()) += ".xmp"); }))
        return PairDoubt::HasOwnFiles;
    if (m_files->realPath(pair.jpeg) != pair.jpeg || m_files->realPath(pair.photo) != pair.photo)
        return PairDoubt::IsLink;

    const auto jpeg_time = m_files->modified(pair.jpeg), photo_time = m_files->modified(pair.photo);
    if (!jpeg_time || !photo_time || distance(*jpeg_time, *photo_time) > MAX_TIME_BETWEEN)
        return PairDoubt::OtherFileTime;
    const auto exported = m_exports ? m_exports->wasExported(pair.jpeg) : false;
    if (!m_exports || !exported)
        return PairDoubt::ExportsUnknown;
    if (*exported)
        return PairDoubt::Exported;
    const auto jpeg = m_source->readJpegInfo(pair.jpeg);
    if (!jpeg)
        return PairDoubt::JpegUnreadable;
    if (jpeg->software.contains(model::PROGRAM_NAME))
        return PairDoubt::Exported;
    if (!isFromCamera(*jpeg))
        return PairDoubt::OtherProgram;
    const auto photo = m_source->readInfo({pair.photo});
    if (!photo)
        return PairDoubt::PhotoUnreadable;
    const model::Metadata & a = jpeg->metadata, & b = photo->metadata;
    if (!a.capture_time || !b.capture_time || a.model.empty() || b.model.empty())
        return PairDoubt::NoCaptureData;
    if (a.capture_time->local != b.capture_time->local)
        return PairDoubt::OtherCaptureTime;
    if (a.model != b.model)
        return PairDoubt::OtherCamera;
    return std::nullopt;
}
}
