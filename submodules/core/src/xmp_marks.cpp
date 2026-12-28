#include <xmp_marks.h>

#include <utility>
#include <core/jpeg_pairs.h>
#include <file_names.h>
#include <xmp_rating.h>

namespace fs = std::filesystem;

namespace core
{
namespace
{
constexpr size_t LARGEST_FILE = 16 * 1024 * 1024;
}

XmpMarks::XmpMarks(std::shared_ptr<FileSystem> files, Report report) : m_files(std::move(files)), m_report(std::move(report))
{
}

XmpMarks::Names XmpMarks::namesIn(const std::vector<fs::path> & names)
{
    Names result;
    for (const fs::path & name : names)
        if (isSameName(name.extension(), ".xmp"))
            result.emplace(nameKey(name.stem()), name);
    return result;
}

std::optional<Mark> XmpMarks::read(const model::PhotoId & photo, const Names & names)
{
    if (names.empty())
        return Mark();
    bool is_known = true;
    for (const fs::path & start : {photo.path.filename(), photo.path.stem()})
    {
        const auto name = names.find(nameKey(start));
        if (name == names.end())
            continue;
        const fs::path file = photo.path.parent_path() / name->second;
        const auto text = m_files->read(file, LARGEST_FILE + 1);
        if (!text && text.error().code == model::ErrorCode::NotFound)
            continue;
        const auto rating = !text ? std::unexpected(text.error()) : text->size() > LARGEST_FILE ?
            std::unexpected(model::Error{model::ErrorCode::Unsupported, "the file is too large"}) : readXmpRating(*text);
        if (!rating)
        {
            is_known = false;
            note(file, rating.error().message);
        }
        else if (*rating)
            return **rating < 0 ? Mark{0, Flag::Rejected} : Mark{**rating};
    }
    return is_known ? std::optional(Mark()) : std::nullopt;
}

void XmpMarks::note(const fs::path & file, const std::string & reason)
{
    {
        const std::lock_guard lock(m_mutex);
        if (!m_noted.insert(file).second)
            return;
    }
    if (m_report)
        m_report(file, reason);
}
}
